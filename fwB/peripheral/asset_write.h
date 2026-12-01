/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_ASSET_WRITE_H
#define ESL_ASSET_WRITE_H

/* Persistent asset writer; caller must authorize the current BLE connection. */
static struct {
    uint32_t base, generation, crc, running_crc, image_crc;
    uint16_t length, at, erased;
    uint8_t kind, slot;
} upload;
#ifdef ESL_RGB_OFFLINE
static struct {
    uint32_t at, crc, running_crc;
    unsigned erased;
    bool active;
    uint8_t page[256];
} rgb_upload;
#endif

static void flash_begin(uint8_t command)
{
    GPIO_SetInactive(GPIO_PORT_0, GPIO_PIN_3);
    (void)flash_xfer(command);
}

static void flash_end(void) { GPIO_SetActive(GPIO_PORT_0, GPIO_PIN_3); }

static uint8_t flash_status(void)
{
    flash_begin(5);
    uint8_t status = flash_xfer(0);
    flash_end();
    return status;
}

static bool flash_wait(void)
{
    /* Bounded polls; do not pause BLE interrupts. */
    for (unsigned i = 0; i < 120000U; ++i)
        if (!(flash_status() & 1U)) return true;
    return false;
}

static bool flash_wren(void)
{
    if (!flash_wait()) return false;
    flash_begin(6);
    flash_end();
    return (flash_status() & 3U) == 2U;
}

static bool asset_writable(uint32_t addr, unsigned len)
{
#ifdef ESL_RGB_OFFLINE
    const uint32_t rgb_end = PANEL_RGB_SLOT + PANEL_RGB_SECTORS * PANEL_FLASH_SECTOR;
    if (addr >= PANEL_RGB_SLOT && addr < rgb_end && len <= rgb_end - addr) return true;
    const uint32_t start = PANEL_IMAGE_SLOT_B;
#else
    const uint32_t start = PANEL_ASSET_START;
#endif
    return addr >= start && addr < PANEL_ASSET_END && len <= PANEL_ASSET_END - addr;
}

static bool flash_program(uint32_t addr, const uint8_t *p, unsigned len)
{
    if (!len || !asset_writable(addr, len) ||
        len > 256U - (addr & 255U) || !flash_wren()) return false;
    flash_begin(2);
    (void)flash_xfer(addr >> 16);
    (void)flash_xfer(addr >> 8);
    (void)flash_xfer(addr);
    for (unsigned i = 0; i < len; ++i) (void)flash_xfer(p[i]);
    flash_end();
    if (!flash_wait()) return false;
    uint8_t readback[32];
    while (len)
    {
        unsigned n = len > sizeof(readback) ? sizeof(readback) : len;
        flash_read(addr, readback, n);
        if (memcmp(readback, p, n)) return false;
        len -= n;
        p += n;
        addr += n;
    }
    return true;
}

static bool flash_blank(uint32_t addr, unsigned len)
{
    uint8_t data[64];
    while (len)
    {
        unsigned n = len > sizeof(data) ? sizeof(data) : len;
        flash_read(addr, data, n);
        for (unsigned i = 0; i < n; ++i)
            if (data[i] != 0xff) return false;
        addr += n;
        len -= n;
    }
    return true;
}

static bool flash_erase_asset_sector(uint32_t addr)
{
    if ((addr & (PANEL_FLASH_SECTOR - 1U)) ||
        !asset_writable(addr, PANEL_FLASH_SECTOR) || !flash_wren()) return false;
    flash_begin(0x20);
    (void)flash_xfer(addr >> 16);
    (void)flash_xfer(addr >> 8);
    (void)flash_xfer(addr);
    flash_end();
    return flash_wait() && flash_blank(addr, PANEL_FLASH_SECTOR);
}

static void asset_put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i, v >>= 8) p[i] = v;
}

static bool asset_commit_header(uint32_t base, unsigned kind, unsigned length,
                                uint32_t generation, uint32_t crc)
{
    uint8_t h[20] = {0};
    asset_put32(h, PANEL_RECORD_MAGIC);
    h[4] = kind;
    h[6] = length;
    h[7] = length >> 8;
    asset_put32(h + 8, generation);
    asset_put32(h + 12, crc);
    asset_put32(h + 16, asset_crc_update(0xffffffffU, h, 16) ^ 0xffffffffU);
    return flash_program(base, h, sizeof(h));
}

static bool asset_set_name(const uint8_t *p, unsigned n)
{
    if (upload.base || !asset_name_valid(p, n)) return false;
#ifdef ESL_RGB_OFFLINE
    if (rgb_upload.active) return false;
#endif
    uint8_t next[PANEL_SETTINGS_LEN] = {0};
    memcpy(next, settings, PANEL_CONFIG_LEN);
    next[PANEL_CONFIG_LEN] = n;
    memcpy(next + PANEL_CONFIG_LEN + 1U, p, n);
    uint32_t *g = asset_generations[PANEL_ASSET_CONFIG - 1U];
    const unsigned slot = g[0] && g[0] >= g[1];
    const uint32_t generation = g[!slot];
    const uint32_t base = slot ? PANEL_CFG_SLOT_B : PANEL_CFG_SLOT_A;
    if (generation == UINT32_MAX) return false;
    g[slot] = 0;
    if (!flash_erase_asset_sector(base) || !flash_program(base + PANEL_RECORD_HEADER, next, sizeof(next)) ||
        !asset_commit_header(base, PANEL_ASSET_CONFIG, sizeof(next), generation + 1U,
                             asset_crc_update(0xffffffffU, next, sizeof(next)) ^ 0xffffffffU)) return false;
    g[slot] = generation + 1U;
    memcpy(settings, next, sizeof(settings));
    return true;
}

#ifdef ESL_RGB_OFFLINE
/* Header sector is erased first; an interrupted replacement is not bootable. */
static bool asset_rgb_control(const uint8_t *p, unsigned n)
{
    const uint32_t data = PANEL_RGB_SLOT + PANEL_RECORD_HEADER;
    if (p[0] == 0x10 && n == 9 && asset_u32(p + 1) == PANEL_RGB_LEN)
    {
        memset(&rgb_upload, 0, sizeof(rgb_upload));
        rgb_upload.crc = asset_u32(p + 5);
        rgb_upload.running_crc = 0xffffffffU;
        rgb_upload.active = true;
        return true;
    }
    if (!rgb_upload.active) return false;
    if (p[0] == 0x11 && n == 2 && rgb_upload.erased < PANEL_RGB_SECTORS && p[1] == rgb_upload.erased)
    {
        rgb_payload = 0;
        if (!flash_erase_asset_sector(PANEL_RGB_SLOT + p[1] * PANEL_FLASH_SECTOR)) goto fail;
        ++rgb_upload.erased;
        return true;
    }
    if (rgb_upload.erased != PANEL_RGB_SECTORS) return false;
    if (p[0] == 0x12 && n > 5 && asset_u32(p + 1) == rgb_upload.at && n - 5 <= PANEL_RGB_LEN - rgb_upload.at)
    {
        p += 5;
        n -= 5;
        rgb_upload.running_crc = asset_crc_update(rgb_upload.running_crc, p, n);
        while (n)
        {
            unsigned at = rgb_upload.at & 255U;
            unsigned count = n < 256U - at ? n : 256U - at;
            memcpy(rgb_upload.page + at, p, count);
            rgb_upload.at += count;
            if ((rgb_upload.at & 255U) == 0 &&
                !flash_program(data + rgb_upload.at - 256U, rgb_upload.page, 256U)) goto fail;
            p += count;
            n -= count;
        }
        return true;
    }
    if (p[0] == 0x13 && n == 1 && rgb_upload.at == PANEL_RGB_LEN)
    {
        uint8_t h[16];
        if ((rgb_upload.running_crc ^ 0xffffffffU) != rgb_upload.crc) goto fail;
        asset_put32(h, PANEL_RGB_MAGIC);
        asset_put32(h + 4, PANEL_RGB_LEN);
        asset_put32(h + 8, rgb_upload.crc);
        asset_put32(h + 12, asset_crc_update(0xffffffffU, h, 12) ^ 0xffffffffU);
        if (!flash_program(PANEL_RGB_SLOT, h, sizeof(h))) goto fail;
        rgb_payload = data;
        rgb_upload.active = false;
        return true;
    }
    return false;
fail:
    rgb_upload.active = false;
    return false;
}
#endif

/* One acknowledged chunk at a time. BEGIN[kind,length,crc], ERASE[sector],
 * DATA[offset,bytes], COMMIT. No host-supplied address. */
static bool asset_control(const uint8_t *p, unsigned n)
{
    if (!asset_flash || n == 0) return false;
#ifdef ESL_RGB_OFFLINE
    if (p[0] >= 0x10 && p[0] <= 0x13) return !upload.base && asset_rgb_control(p, n);
    if (rgb_upload.active) return false;
#endif
    if (p[0] == 6) return asset_set_name(p + 1, n - 1U);
    if (p[0] == 1 && n == 8)
    {
        unsigned kind = p[1];
#ifdef ESL_RGB_OFFLINE
#ifndef ESL_SPLASH_FIXTURE
        if (kind == 3U) kind = PANEL_ASSET_IMAGE; /* ELI1 on Flash stays type 1. */
        else
#endif
        if (kind != PANEL_ASSET_CONFIG) return false;
#else
        if (kind != PANEL_ASSET_IMAGE && kind != PANEL_ASSET_CONFIG) return false;
#endif
        uint16_t len = kind == PANEL_ASSET_IMAGE ? PANEL_IMAGE_LEN : PANEL_CONFIG_LEN;
        if (asset_u16(p + 2) != len) return false;
        uint32_t a = kind == PANEL_ASSET_IMAGE ? PANEL_IMAGE_SLOT_A : PANEL_CFG_SLOT_A;
        uint32_t b = kind == PANEL_ASSET_IMAGE ? PANEL_IMAGE_SLOT_B : PANEL_CFG_SLOT_B;
        uint32_t ga = asset_generations[kind - 1][0], gb = asset_generations[kind - 1][1];
        uint32_t gen = ga >= gb ? ga : gb;
        if (gen == UINT32_MAX) return false;
        upload.slot = ga && ga >= gb;
#ifdef ESL_RGB_OFFLINE
        if (kind == PANEL_ASSET_IMAGE) upload.slot = 1;
#endif
        upload.base = upload.slot ? b : a;
        upload.generation = gen + 1;
        upload.kind = kind;
        upload.length = len;
        upload.crc = asset_u32(p + 4);
        upload.running_crc = upload.image_crc = 0xffffffffU;
        upload.at = 0;
        upload.erased = 0;
        return true;
    }
    if (!upload.base) return false;
    unsigned sectors = upload.kind == PANEL_ASSET_IMAGE ? PANEL_IMAGE_SLOT_SIZE / PANEL_FLASH_SECTOR : 1U;
    if (p[0] == 2 && n == 2 && upload.at == 0 && p[1] < sectors && (!p[1] || (upload.erased & 1U)))
    {
        uint32_t address = upload.base + (uint32_t)p[1] * PANEL_FLASH_SECTOR;
        asset_generations[upload.kind - 1][upload.slot] = 0;
#ifdef ESL_RGB_OFFLINE
        if (upload.kind == PANEL_ASSET_IMAGE) splash_payload = factory_splash;
#endif
        if (!flash_blank(address, PANEL_FLASH_SECTOR) && !flash_erase_asset_sector(address))
            return false;
        upload.erased |= (uint16_t)(1U << p[1]);
        return true;
    }
    if (upload.erased != (1U << sectors) - 1U) return false;
    if (p[0] == 3 && n > 3 && asset_u16(p + 1) == upload.at && n - 3 <= upload.length - (unsigned)upload.at)
    {
        uint32_t addr = upload.base + PANEL_RECORD_HEADER + upload.at;
        unsigned len = n - 3;
        if (!flash_program(addr, p + 3, len)) return false;
        /* flash_program has already compared each programmed byte to readback. */
        upload.running_crc = asset_crc_update(upload.running_crc, p + 3, len);
        if (upload.kind == PANEL_ASSET_IMAGE)
        {
            unsigned skip = upload.at < 12U ? 12U - upload.at : 0U;
            if (skip < len)
                upload.image_crc = asset_crc_update(upload.image_crc, p + 3 + skip, len - skip);
        }
        upload.at += len;
        return true;
    }
    if (p[0] == 4 && n == 1 && upload.at == upload.length)
    {
        const uint32_t payload = upload.base + PANEL_RECORD_HEADER;
        unsigned length = upload.length;
        uint32_t crc = upload.crc;
        if ((upload.running_crc ^ 0xffffffffU) != upload.crc) return false;
        if (upload.kind == PANEL_ASSET_IMAGE)
        {
            uint8_t image[12];
            flash_read(payload, image, sizeof(image));
            if (asset_u32(image) != PANEL_IMAGE_MAGIC || asset_u16(image + 4) != 320U ||
                asset_u16(image + 6) != 240U ||
                (upload.image_crc ^ 0xffffffffU) != asset_u32(image + 8)) return false;
        }
        else
        {
            if (!asset_payload_valid(payload, upload.kind, length) ||
                !flash_program(payload + length, settings + length, PANEL_SETTINGS_LEN - length)) return false;
            crc = asset_crc_update(upload.running_crc, settings + length, PANEL_SETTINGS_LEN - length) ^ 0xffffffffU;
            length = PANEL_SETTINGS_LEN;
        }
        bool ok = asset_commit_header(upload.base, upload.kind, length, upload.generation, crc);
        if (ok)
        {
            asset_generations[upload.kind - 1][upload.slot] = upload.generation;
            if (upload.kind == PANEL_ASSET_CONFIG)
            {
                flash_read(payload, settings, PANEL_CONFIG_LEN);
                boot_ms = asset_u16(settings);
            }
#ifdef ESL_RGB_OFFLINE
            else splash_payload = payload;
#else
            else image_payload = payload;
#endif
        }
        upload.base = 0;
        return ok;
    }
    return false;
}
#endif
