// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef MDOOR_H
#define MDOOR_H

#define WIN32_LEAN_AND_MEAN
#include <stdbool.h>
#include <winsock2.h>
#include <windows.h>

enum { LAUNCH_ERROR = 256, CONNECTION_ERROR = 257 };

int start_listener(const wchar_t *node, const wchar_t *batch);
int serve_door(const wchar_t *node, const char *game, const char *program);
int run_door(SOCKET socket, const char *game, const char *node, const char *program, bool raw);

#endif
