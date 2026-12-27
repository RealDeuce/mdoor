// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"
#include "telnet.h"

#include <libdosbox/libdosbox.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <mmsystem.h>
#else
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#endif

struct bridge {
    door_socket socket;
    struct telnet tn;
#ifdef _WIN32
    LARGE_INTEGER frequency, start;
#endif
    uint32_t last_poll, last_progress;
    bool stalled, disconnected;
    uint8_t snapshot[64];
    size_t available;
};

#ifdef _WIN32
static uint32_t ticks(void *context)
{
    struct bridge *b = context;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint32_t)((now.QuadPart - b->start.QuadPart) * 1000 / b->frequency.QuadPart);
}

static void sleep_ms(void *context, uint32_t delay)
{
    (void)context;
    Sleep(delay);
}

/* Mystic waits for us, so there is only one reader and one writer. Winsock
 * doesn't provide a query for FIONBIO. Leave the inherited mode alone. */
static bool ready(struct bridge *b, bool writing)
{
    fd_set set;
    struct timeval timeout = {0, 0};
    FD_ZERO(&set);
    FD_SET(b->socket, &set);
    int n = select(0, writing ? NULL : &set, writing ? &set : NULL, NULL, &timeout);
    if (n == SOCKET_ERROR)
        b->disconnected = true;
    return n > 0;
}

static bool would_block(void)
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}
#else
static uint32_t ticks(void *context)
{
    (void)context;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)now.tv_sec * 1000u + now.tv_nsec / 1000000;
}

static void sleep_ms(void *context, uint32_t delay)
{
    (void)context;
    struct timespec time = {delay / 1000, (delay % 1000) * 1000000L};
    while (nanosleep(&time, &time) && errno == EINTR) {}
}

static bool ready(struct bridge *b, bool writing)
{
    struct pollfd fd = {b->socket, writing ? POLLOUT : POLLIN, 0};
    int n = poll(&fd, 1, 0);
    if (n < 0 && errno != EINTR)
        b->disconnected = true;
    return n > 0;
}

static bool would_block(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}
#endif

static int snapshot(struct bridge *b, uint8_t *data, int size)
{
    if (!ready(b, false))
        return 0;
    int n = recv(b->socket, (char *)data, size, MSG_PEEK);
    if (n > 0)
        return n;
    if (!n || !would_block())
        b->disconnected = true;
    return 0;
}

/* Only remove bytes already seen by MSG_PEEK. */
static void discard(struct bridge *b, size_t count)
{
    uint8_t bytes[sizeof b->snapshot];
    while (count) {
        int n = recv(b->socket, (char *)bytes, (int)count, 0);
        if (n <= 0) {
            b->disconnected = true;
            return;
        }
        count -= n;
    }
}

static int peek_rx(void *context, uint32_t offset, uint8_t *value)
{
    struct bridge *b = context;
    if (b->disconnected)
        return 0;
    if (telnet_peek(&b->tn, b->snapshot, b->available, offset, value))
        return 1;

    uint8_t bytes[sizeof b->snapshot];
    size_t count = snapshot(b, bytes, sizeof bytes);
    /* A shorter peek must not invalidate bytes already in the UART FIFO. */
    if (!count || count < b->available)
        return 0;
    size_t skip = telnet_filter(&b->tn, bytes, count);
    discard(b, skip);
    b->available = count - skip;
    memcpy(b->snapshot, bytes + skip, b->available);
    return !b->disconnected && telnet_peek(&b->tn, b->snapshot, b->available, offset, value);
}

static void consume_rx(void *context)
{
    struct bridge *b = context;
    uint8_t value;
    size_t n = telnet_peek(&b->tn, b->snapshot, b->available, 0, &value);
    if (!n || b->disconnected)
        return;
    discard(b, n);
    telnet_consumed(&b->tn);
    b->available -= n;
    memmove(b->snapshot, b->snapshot + n, b->available);
}

static int write_tx(void *context, uint8_t value)
{
    struct bridge *b = context;
    return !b->disconnected && telnet_write(&b->tn, value);
}

static void flush(struct bridge *b, uint32_t now)
{
    /* select promises room for a write, not for an arbitrary buffer on
     * a blocking socket. Limit both the write size and work per callback. */
    for (unsigned i = 0; i < 64 && b->tn.used && !b->disconnected; ++i) {
        if (!ready(b, true))
            break;
        const uint8_t *wire;
        telnet_pending(&b->tn, &wire);
        int n = send(b->socket, (const char *)wire, 1, 0);
        if (n <= 0) {
            if (!n || !would_block())
                b->disconnected = true;
            break;
        }
        telnet_sent(&b->tn, n);
        b->last_progress = now;
    }

    /* Also bound libdosbox's own final UART drain on a stopped reader. */
    if (!b->tn.used || !b->stalled)
        b->last_progress = now;
    b->stalled = b->tn.used != 0;
    if (b->stalled && now - b->last_progress >= 15000) {
        fprintf(stderr, "mdoor: socket output stalled for 15 seconds\n");
        b->disconnected = true;
    }
}

static int stop_requested(void *context)
{
    struct bridge *b = context;
    uint32_t now = ticks(b);
    if (!b->disconnected && now != b->last_poll) {
        b->last_poll = now;
        uint8_t byte;
        snapshot(b, &byte, 1); /* Check EOF even if the guest ignores COM1. */
        flush(b, now);
    }
    return b->disconnected;
}

static int carrier_present(void *context)
{
    return !stop_requested(context);
}

int run_door(door_socket socket, const char *game, const char *node, const char *program,
             const char *number, bool raw)
{
    const libdosbox_api_v2 *api = libdosbox_get_api(LIBDOSBOX_ABI_V2);
    struct bridge b = {0};
    b.socket = socket;
    bool clock_ok = true;
#ifdef _WIN32
    clock_ok = QueryPerformanceFrequency(&b.frequency) && QueryPerformanceCounter(&b.start);
#endif
    if (!api || !clock_ok) {
        fprintf(stderr, "mdoor: libdosbox ABI v2 or performance clock unavailable\n");
        return LAUNCH_ERROR;
    }
    const libdosbox_drive drives[] = {
        {game, 0, 'C'}, {node, LIBDOSBOX_DRIVE_READ_ONLY, 'D'}
    };
    const libdosbox_clock clock = {&b, ticks, sleep_ms};
    const libdosbox_serial serial = {
        &b, 115200, carrier_present, peek_rx, consume_rx, write_tx
    };
    libdosbox_launch launch = {0};
    launch.drives = drives;
    launch.drive_count = 2;
    launch.program = program;
    launch.arguments = number;
    launch.clock = &clock;
    launch.serial = &serial;
    launch.stop_requested = stop_requested;
    launch.context = &b;

    telnet_start(&b.tn, raw);
    flush(&b, ticks(&b));

    libdosbox_result result = {0};
#ifdef _WIN32
    bool timer = timeBeginPeriod(1) == TIMERR_NOERROR;
#endif
    libdosbox_status status = api->run(&launch, &result);
    while (status == LIBDOSBOX_OK && b.tn.used && !b.disconnected) {
        flush(&b, ticks(&b));
        if (b.tn.used)
            sleep_ms(&b, 1);
    }
#ifdef _WIN32
    if (timer)
        timeEndPeriod(1);
#endif
    if (b.disconnected || status == LIBDOSBOX_SERIAL_DISCONNECTED) {
        fprintf(stderr, "mdoor: caller connection lost\n");
        return CONNECTION_ERROR;
    }
    if (status != LIBDOSBOX_OK) {
        if (status == LIBDOSBOX_LOAD_FAILED)
            fprintf(stderr, "mdoor: failed to load %s (DOS error %u)\n", program, result.dos_error);
        else
            fprintf(stderr, "mdoor: libdosbox failed (status %u)\n", status);
        return LAUNCH_ERROR;
    }
    return (int)result.exit_code;
}
