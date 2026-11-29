/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_PANEL_RECT_H
#define ESL_PANEL_RECT_H

/* A0/A2/A3/A4/A5: id,x,y,w,h,bg,fg (LE16), CRC32 (LE32), data.
 * A0 uses MSB-first mono pixels; A2 uses big-endian RGB565 (bg/fg = 0).
 * A3 receives without drawing; A4 uses LZ4 (bg = wire length, fg = 0).
 * A5: four BE RGB565 colors, then packed MSB-first 2bpp indices; bg/fg = 0.
 * A1: id and byte offset (LE16), then more data. Native LCD order. */
#define RECT_INDEX 0xffffU
#define RECT_RAW_BYTES 4096U
#include "rect_lz4.h"
#include "rect_crc32.h"
static uint8_t rect_decoded[RECT_RAW_BYTES];
static struct {
    uint8_t data[RECT_RAW_BYTES];
    uint8_t op;
    uint16_t x, y, w, h, bg, fg, id, at, length;
    uint32_t crc;
} rect;

static bool panel_rect_fragment(const uint8_t *p, unsigned n, bool *notify)
{
    if (n < 3U) { rect.length = 0; return false; }
    const unsigned op = p[0];
    const uint16_t id = asset_u16(p + 1);
    unsigned hdr;
    if ((op == 0xa0 || (op >= 0xa2 && op <= 0xa5)) && n > 19U)
    {
        const unsigned x = asset_u16(p+3), y = asset_u16(p+5);
        const unsigned w = asset_u16(p+7), h = asset_u16(p+9);
        if (!id || x >= LCD_WIDTH || y >= LCD_HEIGHT || !w || !h ||
            w > LCD_WIDTH-x || h > LCD_HEIGHT-y)
            goto invalid;
        const bool compressed = op == 0xa4;
        const unsigned pixels = w*h;
        const unsigned len = op == 0xa0 ? (pixels+7U)/8U :
                             op == 0xa5 ? 8U+(pixels+3U)/4U : pixels*2U;
        const unsigned wire = compressed ? asset_u16(p+11) : len;
        if (len > RECT_RAW_BYTES ||
            (op != 0xa0 && (asset_u16(p+13) || (!compressed && asset_u16(p+11)))) ||
            (compressed && (!wire || wire >= len))) goto invalid;
        rect.op = op;
        rect.x = x; rect.y = y; rect.w = w; rect.h = h;
        rect.bg = asset_u16(p+11); rect.fg = asset_u16(p+13);
        rect.crc = asset_u32(p+15); rect.id = id; rect.at = 0;
        rect.length = wire;
        hdr = 19U;
    }
    else if (op == 0xa1 && n > 5U && rect.length && id == rect.id && asset_u16(p+3) == rect.at)
        hdr = 5U;
    else goto invalid;
    if (n-hdr > (unsigned)(rect.length-rect.at)) goto invalid;
    memcpy(rect.data + rect.at, p + hdr, n-hdr);
    rect.at += n-hdr;
    if (rect.at == rect.length)
    {
#ifdef ESL_PANEL_PERF
        const bool timed = panel_perf_start();
#endif
        unsigned length = rect.length;
        const uint8_t *pixels = rect.data;
        if (rect.op == 0xa4)
        {
            length = (unsigned)rect.w * rect.h * 2U;
            if (!rect_lz4_decode(rect.data, rect.length, rect_decoded, length))
            {
#ifdef ESL_PANEL_PERF
                panel_perf_stop(timed);
#endif
                goto invalid;
            }
            pixels = rect_decoded;
        }
        if (rect_crc32(pixels, length) != rect.crc)
        {
#ifdef ESL_PANEL_PERF
            panel_perf_stop(timed);
#endif
            goto invalid;
        }
        rect.length = 0;
#ifdef ESL_PANEL_PERF
        const uint32_t lcd_start = timed ? SysTick->VAL : 0;
#endif
        if (rect.op != 0xa3) /* A3 is receive-only diagnostics. */
        {
            st7789_set_window(rect.x, rect.y, rect.x+rect.w-1U, rect.y+rect.h-1U);
            if (rect.op == 0xa5) st7789_write_indexed4(rect.data, (uint32_t)rect.w*rect.h);
            else if (rect.op == 0xa0) st7789_write_mono(rect.data, (uint32_t)rect.w*rect.h, rect.bg, rect.fg);
            else st7789_write_be(pixels, length);
        }
#ifdef ESL_PANEL_PERF
        panel_perf_rect(timed, lcd_start, rect.op);
#endif
        mark_result(1, id, RECT_INDEX);
        *notify = true;
    }
    return true;
invalid:
    rect.length = 0;
    mark_result(2, id, RECT_INDEX);
    *notify = true;
    return false;
}
#endif
