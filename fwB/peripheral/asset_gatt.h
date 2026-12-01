/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_ASSET_GATT_H
#define ESL_ASSET_GATT_H

#define ASSET_READ_HANDLE (VERSION_HANDLE - 2U)

/* The selection is connection-local. No raw Flash addresses come from BLE. */
static struct {
    uint32_t flash;
    const uint8_t *ram;
    uint32_t length, crc;
    uint8_t count;
    uint8_t op;
} asset_readback;

static bool asset_read_select(const uint8_t *p, unsigned n)
{
    unsigned kind = p[1];
    uint32_t addr = 0, len = 0, crc = 0;
    const uint8_t *ram = NULL;
    switch (kind)
    {
    case 1:
#ifdef ESL_RGB_OFFLINE
        addr = rgb_payload;
        len = PANEL_RGB_LEN;
#else
        addr = image_payload;
        len = PANEL_IMAGE_LEN;
#endif
        break;
    case 2:
        ram = settings;
        len = PANEL_CONFIG_LEN;
        break;
#ifdef ESL_RGB_OFFLINE
    case 3:
        addr = splash_payload;
        len = PANEL_IMAGE_LEN;
        break;
#endif
    case 4:
        ram = PANEL_NAME;
        len = NAME_LENGTH;
        break;
    default:
        return false;
    }
    if (!addr && !ram) len = 0;
    if (p[0] == 0x20 && n == 7U)
    {
        const uint32_t offset = asset_u32(p + 2);
        unsigned count = p[6];
        if (!count || offset >= len) return false;
        if (count > len - offset) count = len - offset;
        asset_readback.flash = addr ? addr + offset : 0;
        asset_readback.ram = ram ? ram + offset : NULL;
        asset_readback.count = count;
    }
    else if (p[0] == 0x21 && n == 2U)
    {
        if (ram) crc = asset_crc_update(0xffffffffU, ram, len) ^ 0xffffffffU;
        else if (addr)
        {
            uint8_t bytes[4];
            flash_read(addr - PANEL_RECORD_HEADER +
#ifdef ESL_RGB_OFFLINE
                       (kind == 1 ? 8U : 12U),
#else
                       12U,
#endif
                       bytes, sizeof(bytes));
            crc = asset_u32(bytes);
        }
        asset_readback.length = len;
        asset_readback.crc = crc;
    }
    else return false;
    asset_readback.op = p[0];
    return true;
}

static void asset_read_reply(ke_task_id_t src, ke_task_id_t dest, uint16_t handle)
{
    uint16_t len = 2;
    uint8_t status = ATT_ERR_NO_ERROR;
    if (asset_readback.op && !provision_unlocked)
    {
        len = 0;
        status = ATT_ERR_INSUFF_AUTHOR;
    }
    else if (asset_readback.op == 0x21) len = 8;
    else if (asset_readback.op == 0x20)
    {
        const uint16_t mtu = gattc_get_mtu(KE_IDX_GET(src));
        const uint16_t limit = mtu > 2U ? mtu - 2U : 21U;
        len = asset_readback.count;
        if (len > TILE_LIMIT) len = TILE_LIMIT;
        if (len > limit) len = limit; /* strictly below ATT Read-Rsp maximum */
    }
    struct gattc_read_cfm *r = KE_MSG_ALLOC_DYN(GATTC_READ_CFM, src, dest, gattc_read_cfm, len);
    r->handle = handle;
    r->length = len;
    r->status = status;
    if (len && asset_readback.op == 0x21)
    {
        asset_put32(r->value, asset_readback.length);
        asset_put32(r->value + 4, asset_readback.crc);
    }
    else if (len && asset_readback.op == 0x20)
    {
        if (asset_readback.ram) memcpy(r->value, asset_readback.ram, len);
        else flash_read(asset_readback.flash, r->value, len);
    }
    else if (len)
    {
        r->value[0] = 1;
#ifdef ESL_RGB_OFFLINE
        r->value[1] = 1;
#else
        r->value[1] = 0;
#endif
    }
    KE_MSG_SEND(r);
}
#endif
