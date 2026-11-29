/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_RECT_CRC32_H
#define ESL_RECT_CRC32_H

/* CRC-32/ISO-HDLC, same wire value as zlib.crc32. The incremental update
 * takes and returns the raw state; start at 0xffffffffU and XOR once at
 * the end. Two nibble lookups per byte keep the table to 64 bytes. */
static uint32_t rect_crc32_update(uint32_t crc, const uint8_t *p, unsigned n)
{
    static const uint32_t table[16] = {
        0x00000000U, 0x1db71064U, 0x3b6e20c8U, 0x26d930acU,
        0x76dc4190U, 0x6b6b51f4U, 0x4db26158U, 0x5005713cU,
        0xedb88320U, 0xf00f9344U, 0xd6d6a3e8U, 0xcb61b38cU,
        0x9b64c2b0U, 0x86d3d2d4U, 0xa00ae278U, 0xbdbdf21cU,
    };
    while (n--)
    {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15U];
        crc = (crc >> 4) ^ table[crc & 15U];
    }
    return crc;
}

static inline uint32_t rect_crc32(const uint8_t *p, unsigned n)
{
    return rect_crc32_update(0xffffffffU, p, n) ^ 0xffffffffU;
}
#endif
