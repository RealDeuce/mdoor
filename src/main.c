// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"
#include <shellapi.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

/* The first two door32.sys records are unsigned decimal numbers. */
static bool decimal_line(FILE *file, uintptr_t *value)
{
    int c;
    do c = fgetc(file); while (c == ' ' || c == '\t');
    if (c < '0' || c > '9')
        return false;
    uintptr_t n = 0;
    do {
        unsigned digit = c - '0';
        if (n > (UINTPTR_MAX - digit) / 10)
            return false;
        n = n * 10 + digit;
        c = fgetc(file);
    } while (c >= '0' && c <= '9');
    while (c == ' ' || c == '\t')
        c = fgetc(file);
    if (c == '\r')
        c = fgetc(file);
    *value = n;
    return c == '\n' || (c == EOF && !ferror(file));
}

static SOCKET read_socket(const wchar_t *path)
{
    FILE *file = _wfopen(path, L"rb");
    uintptr_t type, number;
    if (!file) {
        fprintf(stderr, "mdoor: cannot open door32.sys\n");
        return INVALID_SOCKET;
    }
    bool valid = decimal_line(file, &type) && type == 2 &&
                 decimal_line(file, &number) && number != INVALID_SOCKET;
    fclose(file);
    if (!valid) {
        fprintf(stderr, "mdoor: expected type 2 and a decimal socket in door32.sys\n");
        return INVALID_SOCKET;
    }

    SOCKET s = (SOCKET)number;
    WSAPROTOCOL_INFOW protocol;
    int size = sizeof protocol;
    if (getsockopt(s, SOL_SOCKET, SO_PROTOCOL_INFOW, (char *)&protocol, &size)) {
        /* Some providers (including Wine) inherit the kernel handle but
         * need a local Winsock descriptor before socket queries work. */
        if (WSAGetLastError() != WSAENOTSOCK ||
            WSADuplicateSocketW(s, GetCurrentProcessId(), &protocol))
            goto invalid;
        SOCKET local = WSASocketW(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO,
                                  &protocol, 0, WSA_FLAG_OVERLAPPED);
        if (local == INVALID_SOCKET)
            goto invalid;
        closesocket(s);
        s = local;
    }
    SOCKADDR_STORAGE peer;
    int length = sizeof peer;
    if (protocol.iSocketType == SOCK_STREAM && protocol.iProtocol == IPPROTO_TCP &&
        !getpeername(s, (struct sockaddr *)&peer, &length))
        return s;
    closesocket(s);
invalid:
    fprintf(stderr, "mdoor: expected an inherited connected TCP socket\n");
    return INVALID_SOCKET;
}

struct path {
    wchar_t directory[MAX_PATH];
    char utf8[MAX_PATH * 3];
};

static bool resolve(struct path *path, const wchar_t *file, char *program)
{
    wchar_t *leaf;
    DWORD len = GetFullPathNameW(file, MAX_PATH, path->directory, &leaf);
    if (len < 4 || len >= MAX_PATH || !leaf ||
        path->directory[1] != L':' || path->directory[2] != L'\\')
        return false;

    if (program) {
        size_t n = wcslen(leaf);
        if (n < 5 || n > 12 || _wcsicmp(leaf + n - 4, L".bat") ||
            wcschr(leaf, L'.') != leaf + n - 4)
            return false;
        DWORD attrs = GetFileAttributesW(path->directory);
        if (attrs == INVALID_FILE_ATTRIBUTES ||
            (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            return false;
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, leaf, -1, program + 3,
                                 13, NULL, NULL))
            return false;
    }
    if (leaf > path->directory + 3)
        --leaf;
    *leaf = 0;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path->directory, -1,
                               path->utf8, sizeof path->utf8, NULL, NULL) != 0;
}

/* Identify the actual directory even when two nodes spell its path differently. */
static HANDLE lock_game(const wchar_t *directory)
{
    HANDLE dir = CreateFileW(directory, FILE_READ_ATTRIBUTES,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (dir == INVALID_HANDLE_VALUE)
        return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    BOOL ok = GetFileInformationByHandle(dir, &info);
    CloseHandle(dir);
    if (!ok)
        return NULL;
    wchar_t name[64];
    swprintf(name, 64, L"Global\\mdoor-%08lx-%08lx%08lx", info.dwVolumeSerialNumber,
             info.nFileIndexHigh, info.nFileIndexLow);
    HANDLE lock = CreateMutexW(NULL, FALSE, name);
    if (lock && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(lock);
        return NULL;
    }
    return lock;
}

enum mode { INHERITED, LISTENER, WORKER };

static int execute(const wchar_t *drop, const wchar_t *batch, bool raw, enum mode mode)
{
    struct path game, node;
    char program[16] = "C:\\";
    if (!resolve(&game, batch, program) || !resolve(&node, drop, NULL)) {
        fprintf(stderr, "mdoor: expected local paths and an existing DOS 8.3 batch file\n");
        return LAUNCH_ERROR;
    }
    if (mode != INHERITED) {
        const wchar_t *name = wcsrchr(drop, L'\\');
        const wchar_t *slash = wcsrchr(drop, L'/');
        if (slash && (!name || slash > name))
            name = slash;
        if (_wcsicmp(name ? name + 1 : drop, L"DOOR.SYS")) {
            fprintf(stderr, "mdoor: --listen requires Mystic's DOOR.SYS\n");
            return LAUNCH_ERROR;
        }
    }
    if (mode == LISTENER)
        return start_listener(node.directory, batch);

    HANDLE lock = lock_game(game.directory);
    if (!lock) {
        fprintf(stderr, "mdoor: game directory busy or unavailable\n");
        return LAUNCH_ERROR;
    }
    int code = LAUNCH_ERROR;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) == 0) {
        if (mode == WORKER)
            code = serve_door(node.directory, game.utf8, program);
        else {
            SOCKET s = read_socket(drop);
            if (s != INVALID_SOCKET) {
                code = run_door(s, game.utf8, node.utf8, program, raw);
                closesocket(s); /* Mystic still owns its handle. Never shut down the connection. */
            }
        }
        WSACleanup();
    } else
        fprintf(stderr, "mdoor: Winsock initialization failed\n");
    CloseHandle(lock);
    return code;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command, int show)
{
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return LAUNCH_ERROR;
    int i = 1;
    enum mode mode = INHERITED;
    bool telnet = false, raw = false, no_window = false;
    for (; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--telnet"))
            telnet = true;
        else if (!wcscmp(argv[i], L"--raw"))
            raw = true;
        else if (mode == INHERITED && !wcscmp(argv[i], L"--listen"))
            mode = LISTENER;
        else if (mode == INHERITED && !wcscmp(argv[i], L"--worker"))
            mode = WORKER;
        else if (!wcscmp(argv[i], L"--no-window"))
            no_window = true;
        else
            break;
    }

    if (!no_window && _fileno(stderr) < 0 && AttachConsole(ATTACH_PARENT_PROCESS))
        freopen("CONOUT$", "w", stderr);

    int code = LAUNCH_ERROR;
    if (!(raw && (telnet || mode != INHERITED)) && argc - i == 2 && wcsncmp(argv[i], L"--", 2))
        code = execute(argv[i], argv[i + 1], raw, mode);
    else
        fprintf(stderr, "Usage: mdoor [--no-window] [--telnet | --raw] door32.sys START.BAT\n"
                        "       mdoor [--no-window] --listen DOOR.SYS START.BAT\n");
    LocalFree(argv);
    return code;
}
