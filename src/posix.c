// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define READY "MDOOR.PORT"

static int inherited_socket(const char *path)
{
    uintptr_t number = read_door32(fopen(path, "rb"));
    if (number == UINTPTR_MAX)
        return -1;

    int type;
    socklen_t len = sizeof type;
    if (number <= INT_MAX && !getsockopt((int)number, SOL_SOCKET, SO_TYPE, &type, &len) &&
        type == SOCK_STREAM) {
        struct sockaddr_storage peer;
        len = sizeof peer;
        if (!getpeername((int)number, (struct sockaddr *)&peer, &len) &&
            (peer.ss_family == AF_INET || peer.ss_family == AF_INET6))
            return (int)number;
    }
    fprintf(stderr, "mdoor: expected an inherited connected TCP socket\n");
    return -1;
}

static bool copy_file(int src, int dst, const char *name)
{
    int in = openat(src, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (in < 0)
        return false;
    struct stat st;
    bool ok = !fstat(in, &st) && S_ISREG(st.st_mode);
    int out = ok ? openat(dst, name, O_WRONLY | O_CREAT | O_EXCL, 0600) : -1;
    ok = out >= 0;
    while (ok) {
        char buffer[16384];
        ssize_t n = read(in, buffer, sizeof buffer);
        if (!n)
            break;
        ok = n > 0 && write(out, buffer, n) == n;
    }
    close(in);
    return out >= 0 && !close(out) && ok;
}

/* Preserve DD's drops before Mystic removes them. Never follow symlinks
 * or traverse other nodes' directories. */
static bool copy_drops(DIR *src, int dst)
{
    int fd = dirfd(src);
    bool found = false;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(src);
        if (!entry)
            return !errno && found;
        const char *name = entry->d_name;
        struct stat st;
        if (fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW))
            return false;
        if (!S_ISREG(st.st_mode))
            continue;
        if (!strcmp(name, READY) || !copy_file(fd, dst, name))
            return false;
        if (!strcasecmp(name, "DOOR.SYS"))
            found = true;
    }
}

static void cleanup(DIR *dir, const char *path)
{
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir))) {
            if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
                unlinkat(dirfd(dir), entry->d_name, 0);
        }
        closedir(dir);
    }
    rmdir(path);
}

static int serve(const char *node, const char *game, const char *program)
{
    char path[PATH_MAX];
    int len = snprintf(path, sizeof path, "%s/mdoor-XXXXXX", node);
    if (len < 0 || (size_t)len >= sizeof path || !mkdtemp(path))
        return LAUNCH_ERROR;

    DIR *src = opendir(node), *dst = opendir(path);
    int listener = -1, client = -1, marker = -1, code = LAUNCH_ERROR;
    if (!src || !dst || !copy_drops(src, dirfd(dst)))
        goto done;

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof addr;
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener < 0 || bind(listener, (struct sockaddr *)&addr, size) ||
        listen(listener, 1) || getsockname(listener, (struct sockaddr *)&addr, &size))
        goto done;

    /* MPL waits for DD to exit before reading the announcement. */
    marker = openat(dirfd(src), READY, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (marker < 0 || dprintf(marker, "%u\r\n", (unsigned)ntohs(addr.sin_port)) < 0)
        goto done;
    pid_t pid = fork();
    if (pid < 0)
        goto done;
    if (pid)
        return 0; /* The child inherits the game lock and owns cleanup. */
    if (setsid() < 0)
        goto done;

    struct pollfd pfd = {listener, POLLIN, 0};
    if (poll(&pfd, 1, 15000) > 0)
        client = accept(listener, NULL, NULL);
    close(listener);
    listener = -1;
    if (client >= 0)
        code = run_door(client, game, path, program, false);
done:
    if (marker >= 0) {
        struct stat own, current;
        if (!fstat(marker, &own) && !fstatat(dirfd(src), READY, &current, AT_SYMLINK_NOFOLLOW) &&
            own.st_dev == current.st_dev && own.st_ino == current.st_ino)
            unlinkat(dirfd(src), READY, 0);
        close(marker);
    }
    if (src)
        closedir(src);
    if (listener >= 0)
        close(listener);
    cleanup(dst, path);
    if (client >= 0)
        close(client);
    return code;
}

static bool split_path(const char *file, char *directory, const char **leaf)
{
    struct stat st;
    if (lstat(file, &st) || !S_ISREG(st.st_mode) || !realpath(file, directory))
        return false;
    char *sep = strrchr(directory, '/');
    if (!sep || sep == directory)
        return false;
    *sep = 0;
    *leaf = sep + 1;
    return true;
}

int main(int argc, char **argv)
{
    bool raw = false, telnet = false, listener = false;
    int i = 1;
    for (; i < argc; ++i) {
        if (!strcmp(argv[i], "--listen"))
            listener = true;
        else if (!strcmp(argv[i], "--raw"))
            raw = true;
        else if (!strcmp(argv[i], "--telnet"))
            telnet = true;
        else if (strcmp(argv[i], "--no-window"))
            break;
    }
    if (argc - i != 2 || !strncmp(argv[i], "--", 2) || (raw && (telnet || listener))) {
        fprintf(stderr, "Usage: mdoor [--telnet | --raw] door32.sys START.BAT\n"
                        "       mdoor --listen DOOR.SYS START.BAT\n");
        return LAUNCH_ERROR;
    }
    char node[PATH_MAX], game[PATH_MAX], program[16];
    const char *drop, *batch;
    if (!split_path(argv[i], node, &drop) || !split_path(argv[i + 1], game, &batch) ||
        (listener && strcasecmp(drop, "DOOR.SYS")) ||
        !strchr(batch, '.') || batch[0] == '.' || strlen(batch) > 12 ||
        strcasecmp(strchr(batch, '.'), ".bat")) {
        fprintf(stderr, "mdoor: expected a drop file and a DOS 8.3 batch file\n");
        return LAUNCH_ERROR;
    }
    snprintf(program, sizeof program, "C:\\%s", batch);
    signal(SIGPIPE, SIG_IGN);
    if (listener) {
        /* Never retain Mystic's SSH connection or shell pipes in the worker. */
        closefrom(3);
        int nullfd = open("/dev/null", O_RDWR);
        if (nullfd < 0)
            return LAUNCH_ERROR;
        for (int fd = 0; fd < 3; ++fd)
            if (dup2(nullfd, fd) < 0)
                return LAUNCH_ERROR;
        if (nullfd > 2)
            close(nullfd);
    }
    int lock = open(game, O_RDONLY | O_DIRECTORY);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "mdoor: game directory busy or unavailable\n");
        return LAUNCH_ERROR;
    }
    if (listener)
        return serve(node, game, program);
    int s = inherited_socket(argv[i]);
    if (s < 0 || s == lock)
        return LAUNCH_ERROR;
    return run_door(s, game, node, program, raw);
}
