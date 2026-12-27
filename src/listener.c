// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define READY L"MDOOR.PORT"

static bool join(wchar_t *path, const wchar_t *dir, const wchar_t *name)
{
    int n = swprintf(path, MAX_PATH, L"%ls\\%ls", dir, name);
    return n > 0 && n < MAX_PATH;
}

static bool snapshot_path(wchar_t *dir, const wchar_t *node, DWORD pid)
{
    int n = swprintf(dir, MAX_PATH, L"%ls\\mdoor-%lu", node, pid);
    return n > 0 && n < MAX_PATH;
}

/* Either process can arrive first. Keep the event alive until the client
 * connects so the launcher cannot miss the worker's notification. */
static HANDLE ready_event(DWORD pid)
{
    wchar_t name[64];
    swprintf(name, 64, L"Local\\mdoor-ready-%lu", pid);
    return CreateEventW(NULL, TRUE, FALSE, name);
}

/* DD waits for the process it starts and removes the drops on return. Start
 * a separate GUI process with NO inherited handles (including the SSH socket).
 * Publish its port to MPL only after the worker has copied the drops
 * and is listening. */
int start_listener(const wchar_t *node, const wchar_t *batch, const char *number)
{
    wchar_t exe[MAX_PATH], ready[MAX_PATH], command[4 * MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!len || len >= MAX_PATH || !join(ready, node, READY) ||
        GetFileAttributesW(ready) != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND)
        return LAUNCH_ERROR;
    int n = swprintf(command, 4 * MAX_PATH,
                     L"\"%ls\" --no-window --worker \"%ls\\DOOR.SYS\" \"%ls\" %hs",
                     exe, node, batch, number);
    if (n <= 0 || n >= 4 * MAX_PATH)
        return LAUNCH_ERROR;

    STARTUPINFOW startup = {0};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION child;
    if (!CreateProcessW(exe, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child))
        return LAUNCH_ERROR;
    CloseHandle(child.hThread);

    int result = LAUNCH_ERROR;
    HANDLE wait[] = {child.hProcess, ready_event(child.dwProcessId)};
    if (wait[1]) {
        /* Only this process can publish the port. A slow worker cannot
         * leave a late response after the launcher has timed out. */
        wchar_t dir[MAX_PATH], pending[MAX_PATH];
        if (WaitForMultipleObjects(2, wait, FALSE, 15000) == WAIT_OBJECT_0 + 1 &&
            snapshot_path(dir, node, child.dwProcessId) && join(pending, dir, READY) &&
            MoveFileW(pending, ready))
            result = 0;
        CloseHandle(wait[1]);
    }
    CloseHandle(child.hProcess);
    if (result)
        fprintf(stderr, "mdoor: cannot start local listener\n");
    return result;
}

/* Snapshot the node's regular files, including any extra drops a sysop put
 * there. Never descend into subdirectories or follow links. */
static bool copy_drops(const wchar_t *node, const wchar_t *dir)
{
    wchar_t src[MAX_PATH], dst[MAX_PATH];
    if (!join(src, node, L"*"))
        return false;
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(src, &entry);
    if (search == INVALID_HANDLE_VALUE)
        return false;
    bool found = false, ok = true;
    do {
        if (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (!join(src, node, entry.cFileName) || !join(dst, dir, entry.cFileName) ||
            !CopyFileW(src, dst, TRUE)) {
            ok = false;
            break;
        }
        if (!_wcsicmp(entry.cFileName, L"DOOR.SYS"))
            found = true;
    } while (FindNextFileW(search, &entry));
    ok = ok && found && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(search);
    return ok;
}

static void cleanup(const wchar_t *dir)
{
    wchar_t path[MAX_PATH];
    if (!join(path, dir, L"*"))
        return;
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(path, &entry);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
                continue;
            if (join(path, dir, entry.cFileName)) {
                if (entry.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(path);
            }
        } while (FindNextFileW(search, &entry));
        FindClose(search);
    }
    RemoveDirectoryW(dir);
}

/* Remove an unclaimed announcement without deleting a later node launch's
 * file. MPL normally consumes the file before making the connection. */
static void unpublish(const wchar_t *path, const char *line, DWORD len)
{
    HANDLE file = CreateFileW(path, GENERIC_READ | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    char data[16];
    DWORD n;
    if (ReadFile(file, data, sizeof data, &n, NULL) && n == len && !memcmp(data, line, n)) {
        FILE_DISPOSITION_INFO info = {TRUE};
        SetFileInformationByHandle(file, FileDispositionInfo, &info, sizeof info);
    }
    CloseHandle(file);
}

static SOCKET wait_for_mystic(const wchar_t *node, const wchar_t *dir)
{
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof addr;
    BOOL exclusive = TRUE;
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET)
        return INVALID_SOCKET;
    SOCKET client = INVALID_SOCKET;
    HANDLE event = ready_event(GetCurrentProcessId());
    wchar_t path[MAX_PATH];
    if (!event ||
        setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof exclusive) ||
        bind(listener, (struct sockaddr *)&addr, len) || listen(listener, 1) ||
        getsockname(listener, (struct sockaddr *)&addr, &len) || !join(path, dir, READY))
        goto done;

    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        goto done;
    char line[16];
    DWORD written;
    int n = snprintf(line, sizeof line, "%u\r\n", (unsigned)ntohs(addr.sin_port));
    BOOL ok = WriteFile(file, line, n, &written, NULL) && written == (DWORD)n;
    CloseHandle(file);
    if (!ok || !SetEvent(event)) {
        DeleteFileW(path);
        goto done;
    }

    struct timeval timeout = {15, 0};
    fd_set set;
    FD_ZERO(&set);
    FD_SET(listener, &set);
    if (select(0, &set, NULL, NULL, &timeout) > 0)
        client = accept(listener, NULL, NULL);
    if (join(path, node, READY))
        unpublish(path, line, written);
done:
    if (event)
        CloseHandle(event);
    closesocket(listener);
    return client;
}

int serve_door(const wchar_t *node, const char *game, const char *program, const char *number)
{
    wchar_t dir[MAX_PATH];
    if (!snapshot_path(dir, node, GetCurrentProcessId()) || !CreateDirectoryW(dir, NULL))
        return LAUNCH_ERROR;

    int code = LAUNCH_ERROR;
    char utf8[3 * MAX_PATH];
    SOCKET client = INVALID_SOCKET;
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, dir, -1, utf8, sizeof utf8, NULL, NULL)
        && copy_drops(node, dir)) {
        client = wait_for_mystic(node, dir);
        if (client != INVALID_SOCKET)
            code = run_door(client, game, utf8, program, number, false);
    }
    cleanup(dir);
    if (client != INVALID_SOCKET)
        closesocket(client);
    return code;
}
