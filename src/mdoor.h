// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef MDOOR_H
#define MDOOR_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>

enum { LAUNCH_ERROR = 256, CONNECTION_ERROR = 257 };

int start_listener(const wchar_t *node, const wchar_t *batch, const char *number);
int serve_door(const wchar_t *node, const char *game, const char *program, const char *number);
typedef SOCKET door_socket;
#else
enum { LAUNCH_ERROR = 125, CONNECTION_ERROR = 126 };
typedef int door_socket;
#endif

uintptr_t read_door32(FILE *file);
int run_door(door_socket socket, const char *game, const char *node, const char *program,
             const char *number, bool raw);

#endif
