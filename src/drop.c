// SPDX-License-Identifier: GPL-2.0-or-later

#include "mdoor.h"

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

uintptr_t read_door32(FILE *file)
{
    uintptr_t type, number;
    if (!file) {
        fprintf(stderr, "mdoor: cannot open door32.sys\n");
        return UINTPTR_MAX;
    }
    bool valid = decimal_line(file, &type) && type == 2 &&
                 decimal_line(file, &number) && number != UINTPTR_MAX;
    fclose(file);
    if (!valid) {
        fprintf(stderr, "mdoor: expected type 2 and a decimal socket in door32.sys\n");
        return UINTPTR_MAX;
    }
    return number;
}
