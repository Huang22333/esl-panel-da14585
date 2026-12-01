/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_ASSET_READ_H
#define ESL_ASSET_READ_H

#include "asset_layout.h"
#include "arch_wdg.h"
#include "rect_crc32.h"

/* Storage format: one 256-byte record header page, then payload. The
 * 20-byte descriptor is written after verifying the payload on Flash. */
static uint16_t asset_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t asset_u32(const uint8_t *p)
{
    return asset_u16(p) | ((uint32_t)asset_u16(p + 2) << 16);
}

static inline uint32_t asset_crc_update(uint32_t crc, const uint8_t *p, unsigned n)
{
    return rect_crc32_update(crc, p, n);
}

#ifndef ASSET_VERIFY_CHUNK
#define ASSET_VERIFY_CHUNK 128U
#endif
static bool asset_crc_matches(uint32_t addr, unsigned len, uint32_t expected)
{
    uint8_t chunk[ASSET_VERIFY_CHUNK];
    uint32_t crc = 0xffffffffU;
#if defined(ESL_PANEL_PERF) && defined(ESL_RGB_OFFLINE)
    uint32_t read_cycles = 0, crc_cycles = 0;
    const bool timed = len == PANEL_RGB_LEN && panel_perf_start();
#endif
    while (len)
    {
        unsigned n = len > sizeof(chunk) ? sizeof(chunk) : len;
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
#if defined(ESL_PANEL_PERF) && defined(ESL_RGB_OFFLINE)
        const uint32_t start = timed ? SysTick->VAL : 0;
#endif
        flash_read(addr, chunk, n);
#if defined(ESL_PANEL_PERF) && defined(ESL_RGB_OFFLINE)
        const uint32_t loaded = timed ? SysTick->VAL : 0;
        read_cycles += (start - loaded) & SysTick_LOAD_RELOAD_Msk;
#endif
        crc = asset_crc_update(crc, chunk, n);
#if defined(ESL_PANEL_PERF) && defined(ESL_RGB_OFFLINE)
        if (timed) crc_cycles += (loaded - SysTick->VAL) & SysTick_LOAD_RELOAD_Msk;
#endif
        len -= n;
        addr += n;
    }
#if defined(ESL_PANEL_PERF) && defined(ESL_RGB_OFFLINE)
    panel_perf_stop(timed);
    if (timed)
    {
        con_kv("[boot perf] verify Flash read us", read_cycles / 16U);
        con_kv("[boot perf] verify CRC us", crc_cycles / 16U);
    }
#endif
    return (crc ^ 0xffffffffU) == expected;
}

static bool asset_name_valid(const uint8_t *p, unsigned n)
{
    if (!n || n > PANEL_NAME_MAX || p[0] == ' ' || p[n - 1] == ' ') return false;
    for (unsigned i = 0; i < n; ++i)
        if (p[i] < ' ' || p[i] > '~') return false;
    return true;
}

static bool asset_payload_valid(uint32_t payload, unsigned kind, unsigned length)
{
    if (kind == PANEL_ASSET_IMAGE)
    {
        uint8_t image[12];
        flash_read(payload, image, sizeof(image));
        if (asset_u32(image) != PANEL_IMAGE_MAGIC || asset_u16(image + 4) != 320 ||
            asset_u16(image + 6) != 240 ||
            !asset_crc_matches(payload + sizeof(image), length - sizeof(image), asset_u32(image + 8)))
            return 0;
    }
    else
    {
        uint8_t cfg[PANEL_SETTINGS_LEN];
        if (length != PANEL_CONFIG_LEN && length != PANEL_SETTINGS_LEN) return false;
        flash_read(payload, cfg, length);
        if (asset_u16(cfg) > PANEL_BOOT_MS_MAX) return false;
        for (unsigned i = 2; i < PANEL_CONFIG_LEN; ++i)
            if (cfg[i] < ' ' || cfg[i] > '~') return false;
        if (length == PANEL_SETTINGS_LEN &&
            !asset_name_valid(cfg + PANEL_CONFIG_LEN + 1U, cfg[PANEL_CONFIG_LEN])) return false;
    }
    return true;
}

static uint32_t asset_check(uint32_t base, unsigned kind, unsigned length)
{
    uint8_t header[20];
    flash_read(base, header, sizeof(header));
    const unsigned stored_len = asset_u16(header + 6);
    if (asset_u32(header) != PANEL_RECORD_MAGIC || asset_u16(header + 4) != kind ||
        (stored_len != length && !(kind == PANEL_ASSET_CONFIG && stored_len == PANEL_SETTINGS_LEN)) ||
        !asset_u32(header + 8) ||
        (asset_crc_update(0xffffffffU, header, 16) ^ 0xffffffffU) != asset_u32(header + 16))
        return 0;
    const uint32_t payload = base + PANEL_RECORD_HEADER;
#ifdef ESL_RGB_OFFLINE
    if (kind == PANEL_ASSET_IMAGE && length == PANEL_IMAGE_LEN)
    {
        /* One Flash pass, preserve both ESR1 and ELI1 CRC checks. */
        uint8_t chunk[ASSET_VERIFY_CHUNK];
        flash_read(payload, chunk, 12U);
        if (asset_u32(chunk) != PANEL_IMAGE_MAGIC || asset_u16(chunk + 4) != 320 ||
            asset_u16(chunk + 6) != 240) return 0;
        const uint32_t expected_inner = asset_u32(chunk + 8);
        uint32_t outer = asset_crc_update(0xffffffffU, chunk, 12U);
        uint32_t inner = 0xffffffffU;
        for (unsigned at = 12U; at < length; )
        {
            const unsigned n = length-at < sizeof(chunk) ? length-at : sizeof(chunk);
            wdg_reload(WATCHDOG_DEFAULT_PERIOD);
            flash_read(payload + at, chunk, n);
            outer = asset_crc_update(outer, chunk, n);
            inner = asset_crc_update(inner, chunk, n);
            at += n;
        }
        return (outer ^ 0xffffffffU) == asset_u32(header + 12) &&
               (inner ^ 0xffffffffU) == expected_inner ? asset_u32(header + 8) : 0;
    }
#endif
    if (!asset_crc_matches(payload, stored_len, asset_u32(header + 12)) ||
        !asset_payload_valid(payload, kind, stored_len))
        return 0;
    return asset_u32(header + 8);
}

/* Validated once before advertising. Writes update this cache only after
 * invalidating or committing a slot; do not rescan whole images in ATT BEGIN. */
static uint32_t asset_generations[2][2];

static uint32_t asset_select(uint32_t a, uint32_t b, unsigned kind, unsigned len)
{
    uint32_t ga = asset_generations[kind - 1][0] = asset_check(a, kind, len);
    uint32_t gb = asset_generations[kind - 1][1] = asset_check(b, kind, len);
    if (!ga && !gb)
        return 0;
    return (gb > ga ? b : a) + PANEL_RECORD_HEADER;
}

static void asset_show_image(uint32_t addr)
{
    uint8_t buf[160];
    uint16_t palette[16];
    flash_read(addr + 12U, buf, 32);
    for (unsigned i = 0; i < 16; ++i)
        palette[i] = (uint16_t)((buf[2 * i] << 8) | buf[2 * i + 1]);
    addr += 44U;
    for (unsigned y = 0; y < 240; ++y)
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
        flash_read(addr, buf, sizeof(buf));
        addr += sizeof(buf);
        /* Landscape scanline maps to a native column. Write in two pieces
         * to reuse the existing 256-pixel receive buffer. */
        for (unsigned x = 0; x < 320; x += 160)
        {
            for (unsigned i = 0; i < 80; ++i)
            {
                uint8_t v = buf[x / 2 + i];
                rx.pixels[2 * i] = palette[v >> 4];
                rx.pixels[2 * i + 1] = palette[v & 15U];
            }
            st7789_set_window(239U - y, x, 239U - y, x + 159U);
            st7789_write_pixels(rx.pixels, 160);
        }
    }
}
#endif
