// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s failed (Win32 %lu)\n", __LINE__, #expr, GetLastError()); \
    exit(1); } } while (0)

static void write_file(const char *name, const char *text)
{
    FILE *file = fopen(name, "wb");
    CHECK(file && fputs(text, file) >= 0 && !fclose(file));
}

static HANDLE launch_command(char *cmd)
{
    STARTUPINFOA startup = {0};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION child;
    CHECK(CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    return child.hProcess;
}

static HANDLE launch(void)
{
    char cmd[] = "mdoor.exe --no-window --telnet \"node files\\door32.sys\" \"game files\\go.bat\"";
    return launch_command(cmd);
}

static void expect_exit(HANDLE process, DWORD expected)
{
    DWORD status;
    if (WaitForSingleObject(process, 15000) != WAIT_OBJECT_0) {
        TerminateProcess(process, 1);
        fprintf(stderr, "mdoor hung\n");
        exit(1);
    }
    CHECK(GetExitCodeProcess(process, &status));
    CloseHandle(process);
    if (status != expected) {
        fprintf(stderr, "mdoor returned %lu, expected %lu\n", status, expected);
        exit(1);
    }
}

static void receive_all(SOCKET s, const char *expected, int size)
{
    char bytes[512];
    int total = 0;
    while (total < size) {
        int n = recv(s, bytes + total, size - total, 0);
        CHECK(n > 0);
        total += n;
    }
    CHECK(!memcmp(bytes, expected, size));
}

static void expect_binary(SOCKET caller)
{
    receive_all(caller, "\xff\xfd\x00\xff\xfb\x00", 6);
}

/* Fill a nonblocking connection until the caller's receive window closes.
 * Then let the door exit with serial output pending and resume reading. */
static void test_backpressure(SOCKET mystic, SOCKET caller, const char *wire)
{
    const char padding[512] = {0};
    int total = 0;
    for (int idle = 0; idle < 3;) {
        int n = send(mystic, padding, sizeof padding, 0);
        if (n == SOCKET_ERROR) {
            CHECK(WSAGetLastError() == WSAEWOULDBLOCK);
            ++idle;
            Sleep(100);
        } else {
            CHECK(n > 0 && total < 16 * 1024 * 1024);
            total += n;
            idle = 0;
        }
    }
    HANDLE child = launch();
    CHECK(send(caller, wire, 257, 0) == 257);
    CHECK(WaitForSingleObject(child, 500) == WAIT_TIMEOUT);
    while (total) {
        int n = total > (int)sizeof padding ? (int)sizeof padding : total;
        receive_all(caller, padding, n);
        total -= n;
    }
    expect_exit(child, 42);
    expect_binary(caller);
    receive_all(caller, wire, 257);
    char byte;
    CHECK(recv(mystic, &byte, 1, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
}

#define PORT_FILE "node files\\MDOOR.PORT"

static HANDLE launch_listener(void)
{
    char cmd[] = "mdoor.exe --no-window --listen \"node files\\DOOR.SYS\" \"game files\\go.bat\"";
    return launch_command(cmd);
}

static SOCKET connect_listener(void)
{
    expect_exit(launch_listener(), 0);
    FILE *file = fopen(PORT_FILE, "rb");
    unsigned port;
    CHECK(file && fscanf(file, "%u", &port) == 1 && port && port <= 65535);
    CHECK(!fclose(file));
    CHECK(DeleteFileA(PORT_FILE));
    /* Like DD, remove the originals before the outbound IT session. */
    CHECK(DeleteFileA("node files\\DOOR.SYS"));
    CHECK(DeleteFileA("node files\\OTHER.TXT"));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((unsigned short)port);
    SOCKET conn = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    DWORD timeout = 5000;
    CHECK(!setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, (char *)&timeout, sizeof timeout));
    CHECK(!connect(conn, (struct sockaddr *)&addr, sizeof addr));
    expect_binary(conn);
    return conn;
}

static void wait_for_cleanup(int seconds)
{
    for (int i = 0; i < seconds * 100; ++i) {
        WIN32_FIND_DATAA data;
        HANDLE search = FindFirstFileA("node files\\mdoor-*", &data);
        if (search == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
            return;
        FindClose(search);
        Sleep(10);
    }
    CHECK(0);
}

static void test_listener(const char *wire)
{
    char raw[] = "mdoor.exe --listen --raw \"node files\\DOOR.SYS\" \"game files\\go.bat\"";
    expect_exit(launch_command(raw), LAUNCH_ERROR);
    char invalid[] = "mdoor.exe --listen \"node files\\DOOR.SYS\" \"game files\\go.bat\" %N";
    expect_exit(launch_command(invalid), LAUNCH_ERROR);
    write_file(PORT_FILE, "1\r\n");
    expect_exit(launch_listener(), LAUNCH_ERROR);
    CHECK(DeleteFileA(PORT_FILE));

    /* No IT call. The worker must expire and clean up the snapshot. */
    expect_exit(launch_listener(), 0);
    CHECK(GetFileAttributesA(PORT_FILE) != INVALID_FILE_ATTRIBUTES);
    wait_for_cleanup(20);
    CHECK(GetFileAttributesA(PORT_FILE) == INVALID_FILE_ATTRIBUTES);

    SOCKET client = connect_listener();
    write_file("node files\\DOOR.SYS", "next caller\r\n");
    write_file("node files\\OTHER.TXT", "next drop file\r\n");
    CHECK(GetFileAttributesA(PORT_FILE) == INVALID_FILE_ATTRIBUTES);
    CHECK(send(client, wire, 257, 0) == 257);
    receive_all(client, wire, 257);
    char byte;
    CHECK(recv(client, &byte, 1, 0) == 0);
    closesocket(client);
    wait_for_cleanup(5);

    client = connect_listener();
    closesocket(client); /* Hangup during the next game. */
    wait_for_cleanup(5);
    expect_exit(launch_listener(), LAUNCH_ERROR); /* No DOOR.SYS left. */
    CHECK(GetFileAttributesA(PORT_FILE) == INVALID_FILE_ATTRIBUTES);
    wait_for_cleanup(5);
}

int main(void)
{
    WSADATA data;
    CHECK(!WSAStartup(MAKEWORD(2, 2), &data));
    SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(!bind(listener, (struct sockaddr *)&addr, sizeof addr));
    CHECK(!listen(listener, 1));
    int len = sizeof addr;
    CHECK(!getsockname(listener, (struct sockaddr *)&addr, &len));
    SOCKET caller = WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_NO_HANDLE_INHERIT);
    CHECK(!connect(caller, (struct sockaddr *)&addr, len));
    SOCKET mystic = accept(listener, NULL, NULL);
    CHECK(mystic != INVALID_SOCKET);
    closesocket(listener);
    CHECK(SetHandleInformation((HANDLE)mystic, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT));
    DWORD timeout = 5000;
    CHECK(!setsockopt(caller, SOL_SOCKET, SO_RCVTIMEO, (char *)&timeout, sizeof timeout));
    CHECK(!setsockopt(mystic, SOL_SOCKET, SO_RCVTIMEO, (char *)&timeout, sizeof timeout));

    write_file("game files\\go.bat", "@echo off\r\nif exist D:\\DOOR.SYS ECHO256.COM\r\n");
    write_file("node files\\DOOR.SYS", "caller\r\n");
    write_file("node files\\OTHER.TXT", "extra drop file\r\n");
    const char *drop = "node files\\door32.sys";
    write_file(drop, "0\r\n123\r\n");
    expect_exit(launch(), LAUNCH_ERROR);
    write_file(drop, "2\r\n18446744073709551616\r\n");
    expect_exit(launch(), LAUNCH_ERROR);
    char records[80];
    snprintf(records, sizeof records, "2\r\n%llu\r\n115200\r\n", (unsigned long long)mystic);
    write_file(drop, records);

    /* An overlapping mapping still permits writes through C. */
    write_file("node files\\same.bat", "@echo off\r\nif \"%1\"==\"37\" if exist D:\\OTHER.TXT echo yes>C:\\MARK.TXT\r\n");
    char same[] = "mdoor.exe \"node files\\door32.sys\" \"node files\\same.bat\" 37";
    expect_exit(launch_command(same), 0);
    expect_binary(caller);
    CHECK(DeleteFileA("node files\\MARK.TXT"));

    char wire[258];
    for (int i = 0; i < 256; ++i)
        wire[i] = (char)i;
    wire[256] = (char)255;
    wire[257] = 'M'; /* First Mystic menu key. */
    HANDLE child = launch();
    expect_binary(caller);
    CHECK(send(caller, "\xff\xfb\x00\xff\xfd\x00\xff\xfd\x5f", 9, 0) == 9);
    CHECK(send(caller, wire, sizeof wire, 0) == sizeof wire);
    expect_exit(child, 42);
    receive_all(caller, "\xff\xfc\x5f", 3);
    receive_all(caller, wire, 257);
    receive_all(mystic, "M", 1);
    CHECK(send(mystic, "menu", 4, 0) == 4);
    receive_all(caller, "menu", 4);

    /* A decoded stream carries a single FF, even before an FD or FA. */
    char raw_cmd[] = "mdoor.exe --no-window --raw \"node files\\door32.sys\" \"game files\\go.bat\"";
    char raw[257];
    memcpy(raw, wire, 256);
    memcpy(raw, "\xff\xfd\x5f\xff\xfa\xff\xff", 7);
    raw[256] = 'R';
    child = launch_command(raw_cmd);
    CHECK(send(caller, raw, sizeof raw, 0) == sizeof raw);
    expect_exit(child, 42);
    receive_all(caller, raw, 256);
    receive_all(mystic, "R", 1);

    u_long mode = 1;
    CHECK(!ioctlsocket(mystic, FIONBIO, &mode));
    test_backpressure(mystic, caller, wire);
    child = launch();
    expect_binary(caller);
    CHECK(send(caller, "x", 1, 0) == 1);
    receive_all(caller, "x", 1);
    closesocket(caller);
    expect_exit(child, CONNECTION_ERROR);
    closesocket(mystic);
    CHECK(DeleteFileA(drop));
    test_listener(wire);
    WSACleanup();
    return 0;
}
