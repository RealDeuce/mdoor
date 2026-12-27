// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef MDOOR_TELNET_H
#define MDOOR_TELNET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Zero-initialize per connection. The socket holds the receive queue. */
struct telnet {
    bool raw; /* Already decoded stream. Keep queuing, bypass Telnet framing. */
    enum { DATA, COMMAND, OPTION, SUBNEG, SUBNEG_IAC } state;
    uint8_t reply;
    uint8_t output[4096];
    size_t head, used;
};

/* Queue the opening negotiations before accepting guest data. */
void telnet_start(struct telnet *tn, bool raw);

/* Parse a MSG_PEEK snapshot. Remove exactly the returned prefix of control
 * bytes from the socket, then leave any payload in place for the UART. */
size_t telnet_filter(struct telnet *tn, const uint8_t *wire, size_t count);

/* Return the wire length of the first payload byte if offset is available,
 * or zero. Consume that many bytes only when DOS reads the head byte. */
size_t telnet_peek(const struct telnet *tn, const uint8_t *wire, size_t count,
                   size_t offset, uint8_t *value);
void telnet_consumed(struct telnet *tn);

bool telnet_write(struct telnet *tn, uint8_t value);
size_t telnet_pending(const struct telnet *tn, const uint8_t **wire);
void telnet_sent(struct telnet *tn, size_t count);

#endif
