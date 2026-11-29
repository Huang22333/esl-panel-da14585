/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_RECT_LZ4_H
#define ESL_RECT_LZ4_H

/* Bounded raw LZ4 block decoder; callers validate the decoded size and CRC. */
static bool rect_lz4_length(const uint8_t **p, const uint8_t *end, unsigned *n)
{
    if (*n != 15U) return true;
    unsigned b;
    do {
        if (*p == end) return false;
        b = *(*p)++;
        *n += b;
    } while (b == 255U);
    return true;
}

static bool rect_lz4_decode(const uint8_t *p, unsigned size, uint8_t *out, unsigned capacity)
{
    const uint8_t *end = p + size;
    unsigned at = 0;
    while (p < end)
    {
        const unsigned token = *p++;
        unsigned n = token >> 4;
        if (!rect_lz4_length(&p, end, &n) || n > (unsigned)(end-p) || n > capacity-at)
            return false;
        memcpy(out+at, p, n);
        at += n;
        p += n;
        if (p == end) return at == capacity;
        if (end-p < 2) return false;
        const unsigned offset = p[0] | ((unsigned)p[1] << 8);
        p += 2;
        if (!offset || offset > at) return false;
        n = token & 15U;
        if (!rect_lz4_length(&p, end, &n) || n+4U > capacity-at) return false;
        n += 4U;
        for (; n; --n, ++at) out[at] = out[at-offset];
    }
    return false;
}
#endif
