/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef TILE_RX_H
#define TILE_RX_H

#include <stddef.h>
#include <stdint.h>

typedef enum tile_result_t {
    TILE_MORE,
    TILE_READY,
    TILE_INVALID
} tile_result_t;

typedef struct tile_rx_t {
    uint16_t pixels[256];
    uint16_t tile_index;
    uint16_t transfer_id;
    uint16_t received;
    uint16_t expected_crc;
} tile_rx_t;

/* Initialize the receiver or discard the current transfer. */
void tile_rx_reset(tile_rx_t *rx);

/* Read tile_index and host-order pixels only after TILE_READY, before another feed/reset. */
tile_result_t tile_rx_feed(tile_rx_t *rx, const uint8_t *data, size_t len);

#endif
