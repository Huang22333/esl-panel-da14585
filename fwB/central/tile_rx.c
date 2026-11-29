/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#include "tile_rx.h"

#include <string.h>

#define TILE_HEADER_BYTES 10U
#define TILE_PAYLOAD_BYTES 512U
#define TILE_COUNT 300U
#define TILE_MAGIC 0xA1U

static uint16_t read_le16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
}

static uint16_t crc16_ccitt_false(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    unsigned int bit;

    while (len != 0U)
    {
        crc ^= (uint16_t)((uint16_t)*data++ << 8);
        for (bit = 0; bit < 8U; ++bit)
            crc = (uint16_t)(((unsigned int)crc << 1) ^
                             ((crc & 0x8000U) ? 0x1021U : 0U));
        --len;
    }
    return crc;
}

void tile_rx_reset(tile_rx_t *rx)
{
    rx->tile_index = 0U;
    rx->transfer_id = 0U;
    rx->received = 0U;
    rx->expected_crc = 0U;
}

tile_result_t tile_rx_feed(tile_rx_t *rx, const uint8_t *data, size_t len)
{
    uint8_t *bytes = (uint8_t *)rx->pixels;
    uint16_t index, id, offset, crc;
    size_t payload_len, pixel;

    if (data == NULL || len <= TILE_HEADER_BYTES ||
        data[0] != TILE_MAGIC || data[9] != 0U)
        goto invalid;

    index = read_le16(data + 1);
    id = read_le16(data + 3);
    offset = read_le16(data + 5);
    crc = read_le16(data + 7);
    payload_len = len - TILE_HEADER_BYTES;
    if (index >= TILE_COUNT || id == 0U || offset >= TILE_PAYLOAD_BYTES ||
        payload_len > TILE_PAYLOAD_BYTES - offset)
        goto invalid;

    if (offset == 0U)
    {
        rx->tile_index = index;
        rx->transfer_id = id;
        rx->received = 0U;
        rx->expected_crc = crc;
    }
    else if (offset != rx->received || index != rx->tile_index ||
             id != rx->transfer_id || crc != rx->expected_crc)
        goto invalid;

    memcpy(bytes + offset, data + TILE_HEADER_BYTES, payload_len);
    rx->received = (uint16_t)(offset + payload_len);
    if (rx->received < TILE_PAYLOAD_BYTES)
        return TILE_MORE;

    if (crc16_ccitt_false(bytes, TILE_PAYLOAD_BYTES) != rx->expected_crc)
        goto invalid;

    for (pixel = 0; pixel < TILE_PAYLOAD_BYTES / 2U; ++pixel)
        rx->pixels[pixel] = (uint16_t)(((uint16_t)bytes[pixel * 2U] << 8) |
                                      bytes[pixel * 2U + 1U]);

    rx->transfer_id = 0U;
    rx->received = 0U;
    return TILE_READY;

invalid:
    tile_rx_reset(rx);
    return TILE_INVALID;
}
