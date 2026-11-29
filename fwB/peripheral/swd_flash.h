/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_SWD_FLASH_HELPER_H
#define ESL_SWD_FLASH_HELPER_H
/* SRAM-only mailbox: J-Link halts the core before updating the command.
 * Never linked into an image offered by the production packer. */
#define SWD_FLASH_CHUNK 16384U
static volatile struct {
    uint32_t cmd, addr, len, result, jedec;
} swd_mailbox __attribute__((used));
static uint8_t swd_data[SWD_FLASH_CHUNK] __attribute__((used, aligned(4)));

static bool swd_write_chunk(uint32_t addr, unsigned len)
{
    for (unsigned off = 0; off < len; off += PANEL_FLASH_SECTOR)
    {
        const uint32_t sector = addr + off;
        if (!flash_wren()) return false;
        flash_begin(0x20);
        (void)flash_xfer(sector >> 16);
        (void)flash_xfer(sector >> 8);
        (void)flash_xfer(sector);
        flash_end();
        if (!flash_wait()) return false;
        for (unsigned page = off; page < off+PANEL_FLASH_SECTOR; page += 256U)
        {
            const uint8_t *p = swd_data + page;
            unsigned i = 0;
            while (i < 256U && p[i] == 0xffU) ++i;
            if (i == 256U) continue;
            const uint32_t a = addr + page;
            if (!flash_wren()) return false;
            flash_begin(0x02);
            (void)flash_xfer(a >> 16);
            (void)flash_xfer(a >> 8);
            (void)flash_xfer(a);
            for (i=0; i<256U; ++i) (void)flash_xfer(p[i]);
            flash_end();
            if (!flash_wait()) return false;
        }
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
    }
    return true;
}

static void swd_flash_loop(void)
{
    GPIO_SetInactive(GPIO_PORT_0, GPIO_PIN_3);
    (void)flash_xfer(0x9f);
    uint32_t id = 0;
    for (unsigned i=0; i<3; ++i) id = (id << 8) | flash_xfer(0);
    GPIO_SetActive(GPIO_PORT_0, GPIO_PIN_3);
    swd_mailbox.jedec = id;
    swd_mailbox.result = 0x600d0000U;
    for (;;)
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
        const uint32_t cmd = swd_mailbox.cmd;
        if (!cmd) continue;
        const uint32_t addr = swd_mailbox.addr, len = swd_mailbox.len;
        bool ok = false;
        if (id == 0xa14013U && len && len <= sizeof(swd_data) && addr < PANEL_FLASH_SIZE && len <= PANEL_FLASH_SIZE-addr)
        {
            if (cmd == 1U) { flash_read(addr, swd_data, len); ok = true; }
            else if (cmd == 2U && addr < PANEL_CFG_SLOT_A && len <= PANEL_CFG_SLOT_A-addr &&
                     !((addr | len) & (PANEL_FLASH_SECTOR-1U)))
                ok = swd_write_chunk(addr, len);
        }
        swd_mailbox.result = ok ? 0x600d0000U | cmd : 0xbad00000U | cmd;
        swd_mailbox.cmd = 0;
    }
}
#endif
