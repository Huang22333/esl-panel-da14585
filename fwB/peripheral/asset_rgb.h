/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_ASSET_RGB_H
#define ESL_ASSET_RGB_H

/* Flash record: R565, length LE32, data CRC LE32, header CRC LE32. */
static uint32_t asset_rgb_select(void)
{
    uint8_t h[16];
    flash_read(PANEL_RGB_SLOT, h, sizeof(h));
    if (asset_u32(h) != PANEL_RGB_MAGIC || asset_u32(h + 4) != PANEL_RGB_LEN ||
        asset_u32(h + 12) != (asset_crc_update(0xffffffffU, h, 12) ^ 0xffffffffU)) return 0;
    const uint32_t data = PANEL_RGB_SLOT + PANEL_RECORD_HEADER;
    return asset_crc_matches(data, PANEL_RGB_LEN, asset_u32(h + 8)) ? data : 0;
}

/* Stored pixels are landscape rows. A slab maps to a native window whose
 * contiguous rows each contain pixels from right-to-left in source Y. */
#define OFFLINE_ROWS 6U
static void asset_draw_slabbed(uint32_t addr, bool indexed)
{
    uint16_t palette[16]; /* byte-swapped for direct little-endian stores */
    const unsigned stride = indexed ? 160U : 640U;
    if (indexed)
    {
        flash_read(addr + 12U, rect.data, 32U);
        for (unsigned i = 0; i < 16U; ++i) palette[i] = asset_u16(rect.data + 2U*i);
        addr += 44U;
    }
#ifdef ESL_PANEL_PERF
    uint32_t read_cycles = 0, pack_cycles = 0, lcd_cycles = 0;
    const bool timed = panel_perf_start();
#endif
    for (unsigned y = 0; y < 240U; y += OFFLINE_ROWS)
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
#ifdef ESL_PANEL_PERF
        const uint32_t start = timed ? SysTick->VAL : 0;
#endif
        flash_read(addr, rect.data, stride * OFFLINE_ROWS);
        addr += stride * OFFLINE_ROWS;
#ifdef ESL_PANEL_PERF
        const uint32_t loaded = timed ? SysTick->VAL : 0;
        read_cycles += (start - loaded) & SysTick_LOAD_RELOAD_Msk;
#endif
        uint8_t *dst = rect_decoded;
        for (unsigned x = 0; x < 320U; ++x)
        {
            for (unsigned row = OFFLINE_ROWS; row-- > 0; )
            {
                const uint8_t *src = rect.data + row * stride;
                if (indexed)
                {
                    const uint8_t v = src[x >> 1];
                    const uint16_t color = palette[(x & 1U) ? (v & 15U) : (v >> 4)];
                    *dst++ = color;
                    *dst++ = color >> 8;
                }
                else
                {
                    *dst++ = src[2U*x];
                    *dst++ = src[2U*x+1U];
                }
            }
        }
#ifdef ESL_PANEL_PERF
        const uint32_t packed = timed ? SysTick->VAL : 0;
        pack_cycles += (loaded - packed) & SysTick_LOAD_RELOAD_Msk;
#endif
        st7789_set_window(240U-y-OFFLINE_ROWS, 0, 239U-y, 319U);
        st7789_write_be(rect_decoded, OFFLINE_ROWS * 640U);
#ifdef ESL_PANEL_PERF
        if (timed) lcd_cycles += (packed - SysTick->VAL) & SysTick_LOAD_RELOAD_Msk;
#endif
    }
#ifdef ESL_PANEL_PERF
    panel_perf_stop(timed);
    if (timed)
    {
        con_kv("[boot perf] draw Flash read us", read_cycles / 16U);
        con_kv("[boot perf] pack us", pack_cycles / 16U);
        con_kv("[boot perf] LCD write us", lcd_cycles / 16U);
    }
#endif
}

#endif
