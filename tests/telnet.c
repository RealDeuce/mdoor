// SPDX-License-Identifier: GPL-2.0-or-later

#include "telnet.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); exit(1); \
} } while (0)

static void expect_output(struct telnet *tn, const uint8_t *bytes, size_t size)
{
    CHECK(tn->used == size);
    while (size) {
        const uint8_t *wire;
        size_t n = telnet_pending(tn, &wire);
        CHECK(n && n <= size && memcmp(wire, bytes, n) == 0);
        /* Simulate short sends. */
        if (n > 3)
            n = 3;
        telnet_sent(tn, n);
        bytes += n;
        size -= n;
    }
}

static void decode(struct telnet *tn, const uint8_t *wire, size_t length,
                   size_t chunk, const uint8_t *expected, size_t size)
{
    size_t used = 0, seen = 0;
    for (size_t end = 0; end < length;) {
        end = end + chunk < length ? end + chunk : length;
        while (used < end) {
            used += telnet_filter(tn, wire + used, end - used);
            uint8_t byte, again;
            size_t n = telnet_peek(tn, wire + used, end - used, 0, &byte);
            if (!n)
                break;
            CHECK(telnet_peek(tn, wire + used, end - used, 0, &again) == n && again == byte);
            CHECK(seen < size && expected[seen++] == byte);
            telnet_consumed(tn);
            used += n;
        }
    }
    CHECK(used == length && seen == size);
}

int main(void)
{
    struct telnet tn = {0};
    const uint8_t opening[] = {255,253,0,255,251,0};
    telnet_start(&tn, false);
    expect_output(&tn, opening, sizeof opening);
    uint8_t payload[256], encoded[257];
    for (int i = 0; i < 256; ++i) {
        encoded[i] = payload[i] = (uint8_t)i;
        CHECK(telnet_write(&tn, payload[i]));
    }
    encoded[256] = 255;
    expect_output(&tn, encoded, sizeof encoded);
    decode(&tn, encoded, sizeof encoded, 1, payload, sizeof payload);

    const uint8_t mixed[] = {
        255,253,95, 255,251,3, 255,252,3, 255,254,95, 255,251,0, 255,253,0,
        13,0, 255,241, 255,250,31,1,255,255,240,2,255,240,
        255,255,255,255,253,95,255,255,250
    };
    const uint8_t plain[] = {13,0,255,255,253,95,255,250};
    const uint8_t replies[] = {255,252,95,255,254,3};
    for (size_t chunk = 1; chunk <= sizeof mixed; ++chunk) {
        decode(&tn, mixed, sizeof mixed, chunk, plain, sizeof plain);
        expect_output(&tn, replies, sizeof replies);
    }
    const uint8_t fifo[] = {255,255,255,255,253,255,241};
    uint8_t byte;
    CHECK(telnet_peek(&tn, fifo, sizeof fifo, 2, &byte) == 2 && byte == 253);
    CHECK(!telnet_peek(&tn, fifo, sizeof fifo, 3, &byte));

    /* Force both escaped data and a raw option reply across the ring end. */
    tn.head = 0;
    while (tn.used < sizeof tn.output - 1)
        CHECK(telnet_write(&tn, 1));
    CHECK(!telnet_write(&tn, 255));
    CHECK(tn.used == sizeof tn.output - 1);
    telnet_sent(&tn, tn.used);
    CHECK(telnet_write(&tn, 255));
    expect_output(&tn, encoded + 255, 2);
    tn.head = 1;
    while (tn.used < sizeof tn.output - 2)
        CHECK(telnet_write(&tn, 0));
    CHECK(telnet_filter(&tn, mixed, 3) == 2);
    CHECK(tn.used == sizeof tn.output - 2);
    telnet_sent(&tn, tn.used);
    CHECK(telnet_filter(&tn, mixed + 2, 1) == 1);
    expect_output(&tn, replies, 3);
    struct telnet raw = {0};
    telnet_start(&raw, true);
    CHECK(raw.used == 0);
    decode(&raw, mixed, sizeof mixed, 1, mixed, sizeof mixed);
    CHECK(telnet_peek(&raw, mixed, sizeof mixed, 1, &byte) == 1 && byte == 253);
    for (size_t i = 0; i < sizeof payload; ++i)
        CHECK(telnet_write(&raw, payload[i]));
    expect_output(&raw, payload, sizeof payload);
    return 0;
}
