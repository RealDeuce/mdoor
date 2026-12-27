// SPDX-License-Identifier: GPL-2.0-or-later

#include "telnet.h"

enum {
    BINARY = 0, SE = 240, SB = 250, WILL = 251, WONT = 252,
    DO = 253, DONT = 254, IAC = 255
};

static void append(struct telnet *tn, uint8_t byte)
{
    tn->output[(tn->head + tn->used) % sizeof tn->output] = byte;
    ++tn->used;
}

static void command(struct telnet *tn, uint8_t verb, uint8_t option)
{
    append(tn, IAC);
    append(tn, verb);
    append(tn, option);
}

void telnet_start(struct telnet *tn, bool raw)
{
    tn->raw = raw;
    if (!raw) {
        command(tn, DO, BINARY);
        command(tn, WILL, BINARY);
    }
}

bool telnet_write(struct telnet *tn, uint8_t value)
{
    bool escape = !tn->raw && value == IAC;
    if (sizeof tn->output - tn->used < (escape ? 2u : 1u))
        return false;
    append(tn, value);
    if (escape)
        append(tn, IAC);
    return true;
}

size_t telnet_pending(const struct telnet *tn, const uint8_t **wire)
{
    size_t contiguous = sizeof tn->output - tn->head;
    *wire = tn->output + tn->head;
    return tn->used < contiguous ? tn->used : contiguous;
}

void telnet_sent(struct telnet *tn, size_t count)
{
    tn->head = (tn->head + count) % sizeof tn->output;
    tn->used -= count;
}

size_t telnet_filter(struct telnet *tn, const uint8_t *wire, size_t count)
{
    if (tn->raw)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        uint8_t byte = wire[i];
        switch (tn->state) {
        case DATA:
            if (byte != IAC || (i + 1 < count && wire[i + 1] == IAC))
                return i;
            tn->state = COMMAND;
            break;
        case COMMAND:
            if (byte == IAC)  /* Escaped data split across two reads. */
                return i;
            if (byte == SB)
                tn->state = SUBNEG;
            else if (byte >= WILL && byte <= DONT) {
                tn->reply = byte == WILL ? DONT : byte == DO ? WONT : 0;
                tn->state = OPTION;
            } else
                tn->state = DATA;
            break;
        case OPTION:
            /* We already requested BINARY both ways. Do not echo replies
             * or wait for agreement. Refuse other positive requests. */
            if (tn->reply && byte != BINARY) {
                if (sizeof tn->output - tn->used < 3)
                    return i;
                command(tn, tn->reply, byte);
            }
            tn->state = DATA;
            break;
        case SUBNEG:
            if (byte == IAC)
                tn->state = SUBNEG_IAC;
            break;
        case SUBNEG_IAC:
            tn->state = byte == SE ? DATA : SUBNEG;
            break;
        }
    }
    return count;
}

size_t telnet_peek(const struct telnet *tn, const uint8_t *wire, size_t count,
                   size_t offset, uint8_t *value)
{
    if (tn->raw) {
        if (offset >= count)
            return 0;
        *value = wire[offset];
        return 1;
    }
    /* Do not look past a command until earlier data has been consumed. */
    if (tn->state != DATA && tn->state != COMMAND)
        return 0;
    size_t first = 1;
    for (size_t i = 0; i < count; ++i) {
        if (wire[i] == IAC && !(i == 0 && tn->state == COMMAND)) {
            if (i + 1 == count || wire[i + 1] != IAC)
                break;
            if (i == 0)
                first = 2;
            ++i;
        }
        if (offset-- == 0) {
            *value = wire[i];
            return first;
        }
    }
    return 0;
}

void telnet_consumed(struct telnet *tn)
{
    tn->state = DATA;
}
