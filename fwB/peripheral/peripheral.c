/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/* DA14585 display GATT server (SPI Flash and SRAM builds). */
#ifndef ESL_FLASH_SURVEY
#define ESL_ASSET_CONTROL 1
#endif
#if defined(ESL_ASSET_CONTROL) && !defined(ESL_PROVISION_KEY)
#include "chacha20.h"
#define ESL_DISPLAY_CODE 1
#endif
#include <string.h>
#include "app_api.h"
#ifdef ESL_FLASH_SURVEY
#include "arch_wdg.h"
#endif
#include "attm.h"
#include "board.h"
#include "console.h"
#include "gattc_task.h"
#include "gattc.h"
#include "gattm_task.h"
#include "rwble_hl_error.h"
#include "tile_rx.h"
#include "user_callback_config.h"
#include "boot_page.h"

#define PANEL_UUID(kind) { kind,0x00,0x49,0xdb,0xe2,0x97,0xa3,0x92,0x6f,0x45,0x91,0xea,0x65,0xa8,0x31,0x8d }
#define BASE_UUID(kind) { kind,0x28 }
#define TILE_LIMIT 244U

static tile_rx_t rx;
static uint16_t svc;
static bool status_subscribed;
#ifdef ESL_ASSET_CONTROL
static bool provision_unlocked;
#endif
#ifdef ESL_DISPLAY_CODE
#ifdef ESL_RGB_OFFLINE
static uint16_t display_code;
#else
static uint32_t display_code[2];
#endif
static timer_hnd code_timer = EASY_TIMER_INVALID_TIMER;
static bool code_shown;
#endif
static bool asset_flash;
#ifdef ESL_RGB_OFFLINE
static uint32_t rgb_payload, splash_payload;
#else
static uint32_t image_payload;
#endif
#include "asset_layout.h"
static uint16_t boot_ms = PANEL_BOOT_MS_DEFAULT;
static uint8_t settings[PANEL_SETTINGS_LEN] = {
    PANEL_BOOT_MS_DEFAULT & 0xffU, PANEL_BOOT_MS_DEFAULT >> 8,
    'E','S','L',' ','D','I','S','P','L','A','Y',' ',' ',' ',' ',' ',' ',' ',' ',' ',
    [PANEL_CONFIG_LEN] = USER_DEVICE_NAME_LEN
};
#define NAME_LENGTH (settings[PANEL_CONFIG_LEN])
#define PANEL_NAME (settings + PANEL_CONFIG_LEN + 1U)
#ifdef ESL_RGB_OFFLINE
static uint32_t factory_splash;
#endif

void panel_device_name(struct app_device_name *name)
{
    name->length = NAME_LENGTH;
    memcpy(name->name, PANEL_NAME, NAME_LENGTH);
}

static void panel_start_advertising(void)
{
    struct gapm_start_advertise_cmd *cmd = app_easy_gap_undirected_advertise_get_active();
    /* Keep the service UUID in ADV; put the complete name in scan response. */
    cmd->info.host.adv_data_len = USER_ADVERTISE_DATA_LEN;
    cmd->info.host.scan_rsp_data_len = NAME_LENGTH + 2U;
    cmd->info.host.scan_rsp_data[0] = NAME_LENGTH + 1U;
    cmd->info.host.scan_rsp_data[1] = 0x09; /* Complete Local Name */
    memcpy(cmd->info.host.scan_rsp_data + 2, PANEL_NAME, NAME_LENGTH);
    app_easy_gap_undirected_advertise_start();
}

static uint8_t status_value[12] = { 1 }; /* version, result, ID[6], transfer LE16, tile LE16 */
static void mark_result(uint8_t result, uint16_t transfer, uint16_t index)
{
    status_value[1] = result;
    status_value[8] = transfer;
    status_value[9] = transfer >> 8;
    status_value[10] = index;
    status_value[11] = index >> 8;
}
/* Bump on firmware releases, even when the wire protocol stays unchanged. */
#ifndef ESL_FW_BUILD
#define ESL_FW_BUILD 1U
#endif

#define PANEL_FEAT_ASSET_READ (1U << 2)
#define PANEL_FEAT_RENAME     (1U << 3)
#define PANEL_FEAT_BOOT_MS    (1U << 4)
#if defined(ESL_ASSET_CONTROL) && defined(ESL_RGB_OFFLINE)
#define PANEL_FEAT_RGB565     (1U << 0)
#ifndef ESL_SPLASH_FIXTURE
#define PANEL_FEAT_SPLASH     (1U << 1)
#endif
#endif
#ifndef PANEL_FEAT_RGB565
#define PANEL_FEAT_RGB565 0U
#endif
#ifndef PANEL_FEAT_SPLASH
#define PANEL_FEAT_SPLASH 0U
#endif
#ifdef ESL_ASSET_CONTROL
#define PANEL_FEATURES (PANEL_FEAT_RGB565 | PANEL_FEAT_SPLASH | PANEL_FEAT_ASSET_READ | PANEL_FEAT_RENAME | PANEL_FEAT_BOOT_MS)
#else
#define PANEL_FEATURES 0U
#endif

static const uint8_t version_value[8] = {
    1, 1, PANEL_FEATURES & 0xffU, PANEL_FEATURES >> 8,
    ESL_FW_BUILD & 0xffU, (ESL_FW_BUILD >> 8) & 0xffU,
    (ESL_FW_BUILD >> 16) & 0xffU, (ESL_FW_BUILD >> 24) & 0xffU,
};
static const uint8_t panel_uuid[] = PANEL_UUID(1);
static const struct gattm_att_desc attributes[] = {
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(2), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(WR, ENABLE) |
                                    PERM(WRITE_REQ, ENABLE) | PERM(WRITE_COMMAND, ENABLE),
      .max_len = PERM(RI, ENABLE) | TILE_LIMIT },
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(3), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(RD, ENABLE) | PERM(NTF, ENABLE),
      .max_len = PERM(RI, ENABLE) | sizeof(status_value) },
    { .uuid = { 0x02, 0x29 }, .perm = PERM(RD, ENABLE) | PERM(WR, ENABLE) | PERM(WRITE_REQ, ENABLE) },
#ifdef ESL_ASSET_CONTROL
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(4), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(WR, ENABLE) |
                                    PERM(WRITE_REQ, ENABLE),
      .max_len = PERM(RI, ENABLE) | TILE_LIMIT },
#endif
#ifdef ESL_PANEL_CONTROLS
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(5), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(RD, ENABLE) |
                                    PERM(WR, ENABLE) | PERM(WRITE_REQ, ENABLE),
      .max_len = PERM(RI, ENABLE) | 5U },
#endif
#ifdef ESL_RECT_DEMO
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(6), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(RD, ENABLE) | PERM(WR, ENABLE) |
                                    PERM(WRITE_REQ, ENABLE) | PERM(WRITE_COMMAND, ENABLE),
      .max_len = PERM(RI, ENABLE) | TILE_LIMIT },
#endif
#ifdef ESL_ASSET_CONTROL
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(7), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(RD, ENABLE),
      .max_len = PERM(RI, ENABLE) | TILE_LIMIT },
#endif
    /* Append only: existing characteristics retain their handle offsets. */
    { .uuid = BASE_UUID(3), .perm = PERM(RD, ENABLE) },
    { .uuid = PANEL_UUID(8), .perm = PERM_VAL(UUID_LEN, PERM_UUID_128) | PERM(RD, ENABLE),
      .max_len = PERM(RI, ENABLE) | sizeof(version_value) },
};
#define VERSION_HANDLE (svc + sizeof(attributes) / sizeof(attributes[0]))

#ifdef ESL_PANEL_CONTROLS
#include "panel_lights.h"
#define CONTROL_HANDLE (svc + 9U)
static uint8_t panel_control(const uint8_t *p, unsigned n)
{
    if (n == 1U && p[0] == 1U)
    {
#ifdef ESL_DISPLAY_CODE
        if (code_shown) return ATT_ERR_WRITE_NOT_PERMITTED;
#endif
        tile_rx_reset(&rx);
        mark_result(0, 0, 0);
        st7789_fill(0);
        return ATT_ERR_NO_ERROR;
    }
    if (n == 2U && p[0] == 2U && p[1] <= 100U)
        lights_configure(0, p + 1, 1);
    else if (n == 4U && p[0] == 3U && p[1] <= 100U && p[2] <= 100U && p[3] <= 100U)
        lights_configure(1, p + 1, 3);
    else
        return ATT_ERR_APP_ERROR;
    return ATT_ERR_NO_ERROR;
}
#else
void SysTick_Handler(void) {}
#endif

void panel_identity(struct bd_addr *addr)
{
    default_app_generate_unique_static_random_addr(addr);
    con_str("[panel] ID ");
    for (unsigned i = 0; i < BD_ADDR_LEN; ++i)
    {
        status_value[2 + i] = addr->addr[BD_ADDR_LEN - 1U - i];
        con_hex(status_value[2 + i], 2);
    }
    con_nl();
}

#ifdef ESL_PANEL_PERF
#include "panel_perf.h"
#endif

void panel_connected(uint8_t conidx, const struct gapc_connection_req_ind *param)
{
#ifdef ESL_PANEL_PERF
    memset(&panel_perf, 0, sizeof(panel_perf));
    memset(panel_perf_formats, 0, sizeof(panel_perf_formats));
    panel_perf.interval = param->con_interval;
    panel_perf.latency = param->con_latency;
#endif
    tile_rx_reset(&rx);
    status_subscribed = false;
    mark_result(0, 0, 0);
    default_app_on_connection(conidx, param);
    if (conidx != GAP_INVALID_CONIDX)
        con_kv("[panel] interval us", param->con_interval * 1250U);
}

/* Separate GPIO SPI avoids retargeting the LCD/DMA SPI. */
static uint8_t flash_xfer(uint8_t out)
{
    uint8_t in = 0;
    for (unsigned i = 0; i < 8; ++i)
    {
        if (out & 0x80U)
            SetWord16(P0_SET_DATA_REG, 1U << 6);
        else
            SetWord16(P0_RESET_DATA_REG, 1U << 6);
        SetWord16(P0_SET_DATA_REG, 1U);
        in = (in << 1) | ((GetWord16(P0_DATA_REG) >> 5) & 1U);
        SetWord16(P0_RESET_DATA_REG, 1U);
        out <<= 1;
    }
    return in;
}

static void flash_read(uint32_t addr, uint8_t *out, unsigned len)
{
#ifdef ESL_RGB_OFFLINE
    st7789_shared_flash_read(addr, out, len);
#ifdef ESL_SPLASH_FIXTURE
    /* The test still clocks Flash, but substitutes a deterministic ELI1
     * record after reading. No Flash writes are needed. */
    if (addr >= 0x6a000U && addr + len <= 0x74000U)
    {
#include "splash_fixture.inc"
        unsigned p = addr - 0x6a000U;
        if (p < sizeof(splash_header))
        {
            const unsigned n = len < sizeof(splash_header) - p ? len : sizeof(splash_header) - p;
            memcpy(out, splash_header + p, n);
            p += n; out += n; len -= n;
        }
        while (len)
        {
            const unsigned offset = p - sizeof(splash_header);
            const unsigned band = offset / 2400U;
            unsigned n = 2400U - offset % 2400U;
            if (n > len) n = len;
            memset(out, band < 16U ? band * 0x11U : 0xffU, n);
            p += n; out += n; len -= n;
        }
    }
#endif
#else
    GPIO_SetInactive(GPIO_PORT_0, GPIO_PIN_3);
    (void)flash_xfer(0x03);
    (void)flash_xfer(addr >> 16);
    (void)flash_xfer(addr >> 8);
    (void)flash_xfer(addr);
    while (len--)
        *out++ = flash_xfer(0);
    GPIO_SetActive(GPIO_PORT_0, GPIO_PIN_3);
#endif
}

#ifdef ESL_RGB_OFFLINE
/* Larger verification reads amortize SPI pad changes and READ headers. */
#define ASSET_VERIFY_CHUNK 512U
#endif
#include "asset_read.h"
#ifdef ESL_RECT_DEMO
#include "panel_rect.h"
#endif
#ifdef ESL_RGB_OFFLINE
#include "asset_rgb.h"
#endif
#ifdef ESL_ASSET_CONTROL
#include "asset_write.h"
#include "asset_gatt.h"
#endif

#ifdef ESL_SWD_FLASH
#include "swd_flash.h"
#endif

static void flash_probe(void)
{
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_3, OUTPUT, PID_GPIO, true);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_0, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_6, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_5, INPUT, PID_GPIO, false);
    GPIO_SetInactive(GPIO_PORT_0, GPIO_PIN_3);
    (void)flash_xfer(0x9f);
    uint32_t id = 0;
    for (unsigned i = 0; i < 3; ++i)
        id = (id << 8) | flash_xfer(0);
    GPIO_SetActive(GPIO_PORT_0, GPIO_PIN_3);
    con_kv_hex("[panel] flash JEDEC", id);
    asset_flash = id == 0xa14013U;
#ifdef ESL_FLASH_SURVEY
    if (id == 0xa14013U)
    {
        uint8_t row[128];
        for (uint32_t top = 0x80000; top > 0x40000; top -= 4096)
        {
            const uint32_t sector = top - 4096;
            unsigned used = 0;
            for (unsigned p = 0; p < 4096; p += sizeof(row))
            {
                wdg_reload(WATCHDOG_DEFAULT_PERIOD);
                flash_read(sector + p, row, sizeof(row));
                for (unsigned j = 0; j < sizeof(row); ++j)
                    used += row[j] != 0xff;
            }
            con_hex(sector, 5);
            con_kv(" nonblank", used);
        }
    }
#endif
    if (id == 0xa14013U)
    {
        /* Read small signatures only. Verify full proposed partitions before writing. */
        static const uint32_t offsets[] = { 0, 0x2000, 0x14000, 0x38000, 0x40000, 0x54000, 0x68000, 0x6a000, 0x7c000, 0x7d000 };
        for (unsigned i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i)
        {
            uint8_t data[8];
            flash_read(offsets[i], data, sizeof(data));
            con_hex(offsets[i], 5);
            con_str(":");
            for (unsigned j = 0; j < sizeof(data); ++j)
            {
                con_str(" ");
                con_hex(data[j], 2);
            }
            con_nl();
        }
    }
}

void panel_init(void)
{
    con_str("\r\nESL DA14585 Peripheral\r\n");
    memcpy(PANEL_NAME, USER_DEVICE_NAME, USER_DEVICE_NAME_LEN);
    flash_probe();
#ifdef ESL_SWD_FLASH
    swd_flash_loop();
#endif
    if (asset_flash)
    {
        uint32_t cfg_addr = asset_select(PANEL_CFG_SLOT_A, PANEL_CFG_SLOT_B, PANEL_ASSET_CONFIG, PANEL_CONFIG_LEN);
        if (cfg_addr)
        {
            uint8_t len[2];
            flash_read(cfg_addr - PANEL_RECORD_HEADER + 6U, len, sizeof(len));
            flash_read(cfg_addr, settings, asset_u16(len));
            boot_ms = asset_u16(settings);
        }
#ifdef ESL_RGB_OFFLINE
        if (asset_check(PANEL_FACTORY_IMAGE_SLOT, PANEL_ASSET_IMAGE, PANEL_IMAGE_LEN))
            factory_splash = PANEL_FACTORY_IMAGE_SLOT + PANEL_RECORD_HEADER;
        asset_generations[0][1] = asset_check(PANEL_IMAGE_SLOT_B, PANEL_ASSET_IMAGE, PANEL_IMAGE_LEN);
        splash_payload = asset_generations[0][1] ? PANEL_IMAGE_SLOT_B + PANEL_RECORD_HEADER : factory_splash;
        con_kv_hex("[panel] 16-color boot asset", splash_payload);
        /* When a splash exists, defer backdrop validation until it is visible. */
        if (!splash_payload || !boot_ms)
        {
            rgb_payload = asset_rgb_select();
            con_kv_hex("[panel] RGB565 offline asset", rgb_payload);
        }
#else
        image_payload = asset_select(PANEL_IMAGE_SLOT_A, PANEL_IMAGE_SLOT_B, PANEL_ASSET_IMAGE, PANEL_IMAGE_LEN);
#ifdef ESL_RECT_DEMO
        if (!image_payload && asset_check(PANEL_FACTORY_IMAGE_SLOT, PANEL_ASSET_IMAGE, PANEL_IMAGE_LEN))
            image_payload = PANEL_FACTORY_IMAGE_SLOT + PANEL_RECORD_HEADER;
#endif
        con_kv("[panel] boot ms", boot_ms);
        con_kv_hex("[panel] offline asset", image_payload);
#endif
    }
    st7789_init();
    tile_rx_reset(&rx);
#ifdef ESL_PANEL_CONTROLS
    backlight_configure(light_state[1]);
#else
    SysTick_Config(SystemCoreClock / 4U);
#endif
    default_app_on_init();
}

static void panel_draw_default(void)
{
#ifdef ESL_RGB_OFFLINE
    if (rgb_payload)
    {
        asset_draw_slabbed(rgb_payload, false);
        con_str("[panel] RGB565 offline image displayed\r\n");
    }
    else
#else
    if (image_payload)
    {
        asset_show_image(image_payload);
        con_str("[panel] offline image displayed\r\n");
    }
    else
#endif
    {
        st7789_test_pattern();
        con_str("[panel] built-in test pattern displayed\r\n");
    }
}

static void panel_show_default(void)
{
    panel_draw_default();
    if (svc)
        panel_start_advertising();
}

/* Before advertising there may be no other IRQ to wake the SDK main loop.
 * Keep the idle intervals below the watchdog deadline; do not feed it in an ISR. */
#define BOOT_WAKE_TICKS MS_TO_TIMERUNITS(250U)
static timer_hnd boot_hold_timer = EASY_TIMER_INVALID_TIMER;
static timer_hnd boot_wake_timer = EASY_TIMER_INVALID_TIMER;

static void panel_boot_hold_done(void)
{
    boot_hold_timer = EASY_TIMER_INVALID_TIMER;
    if (boot_wake_timer != EASY_TIMER_INVALID_TIMER)
    {
        app_easy_timer_cancel(boot_wake_timer);
        boot_wake_timer = EASY_TIMER_INVALID_TIMER;
    }
    panel_show_default();
}

static void panel_boot_wake(void)
{
    boot_wake_timer = app_easy_timer(BOOT_WAKE_TICKS, panel_boot_wake);
    if (boot_wake_timer == EASY_TIMER_INVALID_TIMER)
    {
        app_easy_timer_cancel(boot_hold_timer);
        panel_boot_hold_done();
    }
}

static bool panel_start_boot_hold(void)
{
    boot_hold_timer = app_easy_timer(MS_TO_TIMERUNITS(boot_ms + 9U), panel_boot_hold_done);
    if (boot_hold_timer == EASY_TIMER_INVALID_TIMER) return false;
    boot_wake_timer = app_easy_timer(BOOT_WAKE_TICKS, panel_boot_wake);
    if (boot_wake_timer != EASY_TIMER_INVALID_TIMER) return true;
    app_easy_timer_cancel(boot_hold_timer);
    boot_hold_timer = EASY_TIMER_INVALID_TIMER;
    return false;
}

#ifdef ESL_DISPLAY_CODE
static void panel_expire_code(void)
{
    code_timer = EASY_TIMER_INVALID_TIMER;
#ifdef ESL_RGB_OFFLINE
    display_code = 0;
#else
    memset(display_code, 0, sizeof(display_code));
#endif
    if (code_shown)
    {
        code_shown = false;
        panel_draw_default();
    }
}

static void panel_forget_code(void)
{
    if (code_timer != EASY_TIMER_INVALID_TIMER)
        app_easy_timer_cancel(code_timer);
    panel_expire_code();
}

static bool panel_request_code(void)
{
    if (!asset_flash) return false;
    if (code_shown) return true; /* do not extend the existing challenge */
    code_timer = app_easy_timer(MS_TO_TIMERUNITS(90000U), panel_expire_code);
    if (code_timer == EASY_TIMER_INVALID_TIMER) return false;
#ifdef ESL_RGB_OFFLINE
    uint32_t value;
    do { value = csprng_get_next_uint32(); } while (value >= 4294960000UL);
    display_code = value % 10000U;
#else
    display_code[0] = csprng_get_next_uint32();
    display_code[1] = csprng_get_next_uint32();
#endif
    code_shown = true;
    boot_draw_code(display_code);
    return true;
}
#endif

void panel_register(void)
{
    struct gattm_add_svc_req *m = KE_MSG_ALLOC_DYN(GATTM_ADD_SVC_REQ, TASK_GATTM,
        TASK_APP, gattm_add_svc_req, sizeof(attributes));
    m->svc_desc.start_hdl = 0;
    m->svc_desc.task_id = TASK_APP;
    m->svc_desc.perm = PERM(SVC_PRIMARY, ENABLE) | PERM_VAL(SVC_UUID_LEN, PERM_UUID_128) |
                       PERM(SVC_AUTH, ENABLE);
    m->svc_desc.nb_att = sizeof(attributes) / sizeof(attributes[0]);
    memcpy(m->svc_desc.uuid, panel_uuid, sizeof(panel_uuid));
    memcpy(m->svc_desc.atts, attributes, sizeof(attributes));
    KE_MSG_SEND(m);
}

void panel_adv_complete(uint8_t status)
{
    con_kv("[panel] advertising completion status", status);
}

void panel_disconnected(const struct gapc_disconnect_ind *param)
{
    (void)param;
#ifdef ESL_RECT_DEMO
    rect.length = 0;
#endif
    status_subscribed = false;
    tile_rx_reset(&rx);
#ifdef ESL_ASSET_CONTROL
    provision_unlocked = false;
    asset_readback.op = 0;
    upload.base = 0;
#ifdef ESL_RGB_OFFLINE
    rgb_upload.active = false;
#endif
#endif
#ifdef ESL_DISPLAY_CODE
    panel_forget_code();
#endif
    panel_start_advertising();
#ifdef ESL_PANEL_PERF
    if (panel_perf.fragments) panel_perf_dump();
#endif
}

void panel_message(ke_msg_id_t id, const void *param, ke_task_id_t dest, ke_task_id_t src)
{
#ifdef ESL_PANEL_PERF
    if (id == GAPC_PARAM_UPDATED_IND && KE_TYPE_GET(src) == TASK_GAPC)
    {
        const struct gapc_param_updated_ind *p = param;
        panel_perf.interval = p->con_interval;
        panel_perf.latency = p->con_latency;
        return;
    }
#endif
    if (id == GATTM_ADD_SVC_RSP && KE_TYPE_GET(src) == TASK_GATTM)
    {
        const struct gattm_add_svc_rsp *r = param;
        con_kv("[panel] database status", r->status);
        if (r->status == ATT_ERR_NO_ERROR)
        {
            svc = r->start_hdl;
            con_kv("[panel] service handle", svc);
#ifdef ESL_RGB_OFFLINE
            if (boot_ms && splash_payload)
            {
                con_str("[boot] drawing 16-color splash\r\n");
                asset_draw_slabbed(splash_payload, true);
                con_str("[boot] 16-color splash displayed\r\n");
                /* Let background verification overlap the configured hold. */
                const bool hold = panel_start_boot_hold();
                rgb_payload = asset_rgb_select();
                con_kv_hex("[panel] RGB565 offline asset", rgb_payload);
                if (hold) return;
            }
#else
            if (boot_ms)
            {
                char title[PANEL_CONFIG_LEN - 1U] = {0};
                memcpy(title, settings + 2, PANEL_CONFIG_LEN - 2U);
                boot_draw_page(&status_value[2], title);
                if (panel_start_boot_hold()) return;
            }
#endif
            panel_show_default();
        }
    }
    else if (svc && KE_TYPE_GET(src) == TASK_GATTC && id == GATTC_READ_REQ_IND)
    {
        const struct gattc_read_req_ind *q = param;
#ifdef ESL_ASSET_CONTROL
        if (q->handle == ASSET_READ_HANDLE)
        {
            asset_read_reply(src, dest, q->handle);
            return;
        }
#endif
        uint16_t len = q->handle == svc + 4U ? sizeof(status_value) :
                       q->handle == svc + 5U ? 2U :
                       q->handle == VERSION_HANDLE ? sizeof(version_value) :
#ifdef ESL_RECT_DEMO
                       q->handle == svc + 11U ? 4U :
#endif
#ifdef ESL_PANEL_CONTROLS
                       q->handle == CONTROL_HANDLE ? sizeof(light_state) :
#endif
                       0U;
        struct gattc_read_cfm *r = KE_MSG_ALLOC_DYN(GATTC_READ_CFM, src, dest, gattc_read_cfm, len);
        r->handle = q->handle;
        r->length = len;
        r->status = len ? ATT_ERR_NO_ERROR : ATT_ERR_READ_NOT_PERMITTED;
        if (q->handle == VERSION_HANDLE)
            memcpy(r->value, version_value, len);
        else if (q->handle == svc + 4U)
            memcpy(r->value, status_value, len);
#ifdef ESL_PANEL_CONTROLS
        else if (len == sizeof(light_state))
            memcpy(r->value, light_state, len);
#endif
#ifdef ESL_RECT_DEMO
        else if (len == 4U)
        {
            r->value[0] = 1; /* capability version */
            r->value[1] = 1; /* bit 0: A5 indexed4 */
            r->value[2] = RECT_RAW_BYTES & 0xffU;
            r->value[3] = RECT_RAW_BYTES >> 8;
        }
#endif
        else if (len == 2U)
        {
            r->value[0] = status_subscribed;
            r->value[1] = 0;
        }
        KE_MSG_SEND(r);
    }
    else if (svc && KE_TYPE_GET(src) == TASK_GATTC && id == GATTC_WRITE_REQ_IND)
    {
        const struct gattc_write_req_ind *w = param;
        uint8_t status = ATT_ERR_WRITE_NOT_PERMITTED;
        bool notify = false;
        if (w->handle == svc + 5U && w->offset == 0 && w->length == 2 &&
            asset_u16(w->value) <= 1U)
        {
            status_subscribed = w->value[0] != 0;
            status = ATT_ERR_NO_ERROR;
        }
        else
#ifdef ESL_PANEL_CONTROLS
        if (w->handle == CONTROL_HANDLE)
            status = w->offset == 0 ? panel_control(w->value, w->length) : ATT_ERR_APP_ERROR;
        else
#endif
#ifdef ESL_ASSET_CONTROL
        if (w->handle == svc + 7U && w->offset == 0 && w->length <= TILE_LIMIT)
        {
#ifdef ESL_DISPLAY_CODE
            if (w->length == 1 && w->value[0] == 5)
                status = panel_request_code() ? ATT_ERR_NO_ERROR : ATT_ERR_APP_ERROR;
            else
#endif
            if (w->length && w->value[0] == 0)
            {
#ifdef ESL_DISPLAY_CODE
#ifdef ESL_RGB_OFFLINE
                provision_unlocked = code_shown && w->length == 3 &&
                                     asset_u16(w->value + 1) == display_code;
#else
                provision_unlocked = code_shown && w->length == 9 &&
                                     asset_u32(w->value + 1) == display_code[0] &&
                                     asset_u32(w->value + 5) == display_code[1];
#endif
                panel_forget_code();
#else
                const uint64_t key = ESL_PROVISION_KEY;
                provision_unlocked = w->length == 9 && key == (asset_u32(w->value + 1) |
                    ((uint64_t)asset_u32(w->value + 5) << 32));
#endif
                asset_readback.op = 0;
                upload.base = 0;
#ifdef ESL_RGB_OFFLINE
                rgb_upload.active = false;
#endif
                status = provision_unlocked ? ATT_ERR_NO_ERROR : ATT_ERR_INSUFF_AUTHOR;
            }
            else if (provision_unlocked)
            {
                asset_readback.op = 0;
                const bool ok = w->length >= 2 && (w->value[0] == 0x20 || w->value[0] == 0x21)
                              ? asset_read_select(w->value, w->length)
                              : asset_control(w->value, w->length);
                status = ok ? ATT_ERR_NO_ERROR : ATT_ERR_APP_ERROR;
            }
            else
                status = ATT_ERR_INSUFF_AUTHOR;
        }
        else
#endif
#ifdef ESL_RECT_DEMO
        if (w->handle == svc + 11U)
        {
            if (code_shown) goto confirm_write;
            status = (w->offset == 0 && w->length <= TILE_LIMIT &&
                      panel_rect_fragment(w->value, w->length, &notify)) ? ATT_ERR_NO_ERROR : ATT_ERR_APP_ERROR;
#ifdef ESL_PANEL_PERF
            ++panel_perf.fragments;
            panel_perf.value_bytes += w->length;
            if (status != ATT_ERR_NO_ERROR) ++panel_perf.rejected;
#endif
        }
        else
#endif
        if (w->handle == svc + 2U && w->offset == 0 && w->length <= TILE_LIMIT)
        {
#ifdef ESL_DISPLAY_CODE
            if (code_shown)
                goto confirm_write;
#endif
            tile_result_t result = tile_rx_feed(&rx, w->value, w->length);
            status = result == TILE_INVALID ? ATT_ERR_APP_ERROR : ATT_ERR_NO_ERROR;
            if (result == TILE_INVALID && w->length >= 5U)
            {
                mark_result(2, asset_u16(w->value + 3), asset_u16(w->value + 1));
                notify = true;
            }
            if (result == TILE_READY)
            {
                unsigned x = (rx.tile_index % (LCD_WIDTH / 16U)) * 16U;
                unsigned y = (rx.tile_index / (LCD_WIDTH / 16U)) * 16U;
                st7789_set_window(x, y, x + 15U, y + 15U);
                st7789_write_pixels(rx.pixels, 256);
                mark_result(1, (uint16_t)(w->value[3] | (w->value[4] << 8)), rx.tile_index);
                notify = true;
                con_kv("[panel] wrote index", rx.tile_index);
            }
        }
#ifdef ESL_DISPLAY_CODE
confirm_write: ;
#endif
        struct gattc_write_cfm *r = KE_MSG_ALLOC(GATTC_WRITE_CFM, src, dest, gattc_write_cfm);
        r->handle = w->handle;
        r->status = status;
        KE_MSG_SEND(r);
        if (notify && status_subscribed)
        {
            struct gattc_send_evt_cmd *evt = KE_MSG_ALLOC_DYN(GATTC_SEND_EVT_CMD, src, dest,
                gattc_send_evt_cmd, sizeof(status_value));
            evt->operation = GATTC_NOTIFY;
            evt->seq_num = asset_u16(status_value + 8);
            evt->handle = svc + 4U;
            evt->length = sizeof(status_value);
            memcpy(evt->value, status_value, sizeof(status_value));
            KE_MSG_SEND(evt);
        }
    }
}
