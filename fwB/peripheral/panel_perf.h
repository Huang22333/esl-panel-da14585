/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_PANEL_PERF_H
#define ESL_PANEL_PERF_H

/* SRAM-only measurements. SysTick is shared with the RGB PWM: do not
 * touch it when enabled. At 16 MHz the 24-bit measurement wraps at ~1 s. */
static struct {
    uint32_t fragments, value_bytes, complete, rejected, timed;
    uint32_t verify_cycles, lcd_cycles, max_lcd_cycles;
    uint16_t rx_octets, tx_octets, interval, latency;
} panel_perf;

void panel_data_length(uint8_t conidx, struct gapc_le_pkt_size_ind *param)
{
    (void)conidx;
    panel_perf.rx_octets = param->max_rx_octets;
    panel_perf.tx_octets = param->max_tx_octets;
}

static bool panel_perf_start(void)
{
    if (SysTick->CTRL & SysTick_CTRL_ENABLE_Msk) return false;
    SysTick->LOAD = SysTick_LOAD_RELOAD_Msk;
    SysTick->VAL = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    return true;
}

static void panel_perf_stop(bool timed)
{
    if (timed) SysTick->CTRL = 0;
}

static struct { uint32_t n, verify, lcd; } panel_perf_formats[2]; /* A2, A5 */

static void panel_perf_rect(bool timed, uint32_t lcd_start, uint8_t op)
{
    ++panel_perf.complete;
    if (!timed) return;
    const uint32_t end = SysTick->VAL;
    panel_perf_stop(true);
    const uint32_t lcd = (lcd_start - end) & SysTick_LOAD_RELOAD_Msk;
    panel_perf.verify_cycles += (SysTick_LOAD_RELOAD_Msk - lcd_start);
    panel_perf.lcd_cycles += lcd;
    if (lcd > panel_perf.max_lcd_cycles) panel_perf.max_lcd_cycles = lcd;
    ++panel_perf.timed;
    if (op == 0xa2 || op == 0xa5)
    {
        unsigned i = op == 0xa5;
        ++panel_perf_formats[i].n;
        panel_perf_formats[i].verify += SysTick_LOAD_RELOAD_Msk - lcd_start;
        panel_perf_formats[i].lcd += lcd;
    }
}

static void panel_perf_dump(void)
{
    con_kv("[perf] last interval us", panel_perf.interval * 1250U);
    con_kv("[perf] latency", panel_perf.latency);
    con_kv("[perf] DLE RX octets (0=no event)", panel_perf.rx_octets);
    con_kv("[perf] DLE TX octets (0=no event)", panel_perf.tx_octets);
    con_kv("[perf] fragments", panel_perf.fragments);
    con_kv("[perf] GATT value bytes", panel_perf.value_bytes);
    con_kv("[perf] complete", panel_perf.complete);
    con_kv("[perf] rejected", panel_perf.rejected);
    con_kv("[perf] timed rectangles", panel_perf.timed);
    con_kv("[perf] verify total us", panel_perf.verify_cycles / 16U);
    con_kv("[perf] LCD total us", panel_perf.lcd_cycles / 16U);
    con_kv("[perf] max LCD us", panel_perf.max_lcd_cycles / 16U);
    for (unsigned i = 0; i < 2; ++i)
    {
        const uint32_t n = panel_perf_formats[i].n;
        if (!n) continue;
        con_kv(i ? "[perf] A5 samples" : "[perf] A2 samples", n);
        con_kv(i ? "[perf] A5 verify mean us" : "[perf] A2 verify mean us", panel_perf_formats[i].verify / n / 16U);
        con_kv(i ? "[perf] A5 LCD mean us" : "[perf] A2 LCD mean us", panel_perf_formats[i].lcd / n / 16U);
    }
}
#endif
