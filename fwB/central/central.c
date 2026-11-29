/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/* DA14585 Central smoke test for the test GATT server. */
#include <string.h>
#include "app_api.h"
#include "att.h"
#include "console.h"
#include "datasheet.h"
#include "gattc_task.h"
#include "rwble_hl_error.h"
#include "user_callback_config.h"
#ifdef ESL_BLE_TILE
#include "board.h"
#include "tile_rx.h"
#endif

#ifndef ESL_CONN_INTERVAL_MS
#define ESL_CONN_INTERVAL_MS 30
#endif
#define SCAN_MS 6000U
#define CONNECT_MS 7000U
#define CANCEL_MS 2000U
#define GATT_MS 5000U
#define DISCONNECT_MS 6000U
#define RETRY_MIN_MS 500U
#define RETRY_MAX_MS 4000U
#define READ_LOG_MAX 22U
#ifdef ESL_BLE_TILE
#define AD_UUID16_INCOMPLETE 0x02U
#define AD_UUID16_COMPLETE 0x03U
static const uint8_t win_tile_uuid[] = { 0xf0, 0xff };
#endif
#define AD_UUID128_INCOMPLETE 0x06U
#define AD_UUID128_COMPLETE 0x07U

/* Bluetooth wire order for 8d31a865-ea91-456f-92a3-97e2db490001/0002. */
static const uint8_t service_uuid[ATT_UUID_128_LEN] = {
    0x01, 0x00, 0x49, 0xdb, 0xe2, 0x97, 0xa3, 0x92, 0x6f, 0x45, 0x91, 0xea, 0x65, 0xa8, 0x31, 0x8d
};
static const uint8_t char_uuid[ATT_UUID_128_LEN] = {
    0x02, 0x00, 0x49, 0xdb, 0xe2, 0x97, 0xa3, 0x92, 0x6f, 0x45, 0x91, 0xea, 0x65, 0xa8, 0x31, 0x8d
};

static enum {
    CENTRAL_INIT, CENTRAL_BACKOFF, SCANNING, STOPPING_SCAN, CONNECTING, CANCELING_CONNECT,
    DISCOVER_SVC, DISCOVER_CHAR, READING, LINK_UP, DISCONNECTING,
#ifdef ESL_BLE_TILE
    EXCHANGE_MTU, DISCOVER_CCCD, REGISTER_TILE, SUBSCRIBE_TILE, TILE_STREAM
#endif
} state;

static timer_hnd timer;
static uint16_t retry_ms = RETRY_MIN_MS;
static struct gap_bdaddr candidate;
static bool candidate_found;
static uint8_t service_uuid_len;
static const uint8_t *target_service_uuid;
static uint8_t connection = GAP_INVALID_CONIDX;
static uint16_t connection_handle, svc_start, svc_end, value_handle;
static uint8_t char_properties;
static uint16_t gatt_seq;
#ifndef ESL_BLE_TILE
static bool got_read;
static uint16_t read_length;
static uint8_t read_value[READ_LOG_MAX];
#endif

static void deadline(void);

#ifdef ESL_BLE_TILE
static tile_rx_t tile_rx;
static uint16_t cccd_handle, next_char_decl, descriptor_end;

void SysTick_Handler(void)
{
}
#endif

static void log_status(const char *label, uint8_t status)
{
    con_str(label);
    con_hex(status, 2);
    con_nl();
}

static void stop_timer(void)
{
    if (timer != EASY_TIMER_INVALID_TIMER)
    {
        app_easy_timer_cancel(timer);
        timer = EASY_TIMER_INVALID_TIMER;
    }
}

/* Recover from a controller that did not acknowledge cancellation or disconnect. */
static void restart(void)
{
    con_str("[central] controller recovery reset\r\n");
    SetBits16(SYS_CTRL_REG, REMAP_ADR0, 0);
    SetBits16(SYS_CTRL_REG, SW_RESET, 1);
}

static void arm_timer(uint16_t ms)
{
    stop_timer();
    timer = app_easy_timer(MS_TO_TIMERUNITS(ms), deadline);
    if (timer == EASY_TIMER_INVALID_TIMER)
        restart();
}

static void retry(void)
{
    state = CENTRAL_BACKOFF;
    con_kv("[central] retry ms", retry_ms);
    arm_timer(retry_ms);
    if (retry_ms < RETRY_MAX_MS)
        retry_ms *= 2;
}

void central_init(void)
{
#ifdef ESL_BLE_TILE
    con_str("\r\nESL DA14585 Central tile v1 (dual UUID)\r\n");
    st7789_init();
    st7789_fill(0);
    tile_rx_reset(&tile_rx);
    if (SysTick_Config(SystemCoreClock / 4U) != 0)
        restart();
#else
    con_str("\r\nESL DA14585 Central test\r\n");
#endif
    default_app_on_init();
    arm_timer(CANCEL_MS);
}

void central_scan_start(void)
{
    candidate_found = false;
    state = SCANNING;
    con_str("[central] scan start\r\n");
    app_easy_gap_start_scan();
    arm_timer(SCAN_MS);
}

static bool select_advertised_service(const uint8_t *data, size_t len)
{
    while (len != 0)
    {
        unsigned field = *data++;
        --len;
        if (field == 0 || field > len)
            break;
        const uint8_t *uuid = NULL;
        unsigned width = 0;
#ifdef ESL_BLE_TILE
        if (data[0] == AD_UUID16_INCOMPLETE || data[0] == AD_UUID16_COMPLETE)
        {
            uuid = win_tile_uuid;
            width = sizeof(win_tile_uuid);
        }
#endif
        if (data[0] == AD_UUID128_INCOMPLETE || data[0] == AD_UUID128_COMPLETE)
        {
            uuid = service_uuid;
            width = sizeof(service_uuid);
        }
        if (width != 0 && (field - 1) % width == 0)
        {
            for (unsigned offset = 1; offset < field; offset += width)
                if (!memcmp(data + offset, uuid, width))
                {
                    target_service_uuid = uuid;
                    service_uuid_len = width;
                    return true;
                }
        }
        data += field;
        len -= field;
    }
    return false;
}

static void stop_scan(void)
{
    state = STOPPING_SCAN;
    app_easy_gap_scan_stop();
    arm_timer(CANCEL_MS);
}

void central_report(const struct gapm_adv_report_ind *param)
{
    const struct adv_report *report = &param->report;
    if (state != SCANNING || (report->evt_type != ADV_CONN_UNDIR && report->evt_type != LL_SCAN_RSP) ||
        report->data_len > sizeof(report->data) || !select_advertised_service(report->data, report->data_len))
        return;

    candidate.addr = report->adv_addr;
    candidate.addr_type = report->adv_addr_type;
    candidate_found = true;
    con_str("[central] UUID match addr=");
    for (unsigned i = BD_ADDR_LEN; i > 0;)
    {
        con_hex(candidate.addr.addr[--i], 2);
        if (i != 0)
            con_str(":");
    }
    log_status(" type=", candidate.addr_type);
    stop_scan();
}

void central_scan_complete(uint8_t status)
{
    if (state != STOPPING_SCAN && state != SCANNING)
        return;
    log_status("[central] scan complete status=", status);
    if (candidate_found && (status == GAP_ERR_CANCELED || status == GAP_ERR_NO_ERROR || status == GAP_ERR_TIMEOUT))
    {
        state = CONNECTING;
        con_str("[central] connect start\r\n");
        app_easy_gap_start_connection_to_set(candidate.addr_type, candidate.addr.addr,
                                             MS_TO_DOUBLESLOTS(ESL_CONN_INTERVAL_MS));
        app_easy_gap_start_connection_to();
        arm_timer(CONNECT_MS);
    }
    else
        retry();
}

void central_connect_failed(void)
{
    if (state == CONNECTING || state == CANCELING_CONNECT)
    {
        con_str("[central] connect canceled\r\n");
        retry();
    }
}

static void discover(uint8_t op, uint16_t start, uint16_t end, const uint8_t *uuid, uint8_t uuid_len)
{
    /* The DA14585 ROM validates the UUID width even for unfiltered discovery. */
    static const uint8_t ignored_uuid[ATT_UUID_16_LEN] = { 0, 0 };
    if (uuid == NULL)
    {
        uuid = ignored_uuid;
        uuid_len = sizeof(ignored_uuid);
    }
    struct gattc_disc_cmd *cmd = KE_MSG_ALLOC_DYN(GATTC_DISC_CMD, KE_BUILD_ID(TASK_GATTC, connection),
                                                  TASK_APP, gattc_disc_cmd, uuid_len);
    cmd->operation = op;
    cmd->uuid_len = uuid_len;
    cmd->seq_num = ++gatt_seq;
    cmd->start_hdl = start;
    cmd->end_hdl = end;
    if (uuid_len != 0)
        memcpy(cmd->uuid, uuid, uuid_len);
    KE_MSG_SEND(cmd);
    arm_timer(GATT_MS);
}

#ifndef ESL_BLE_TILE
static void read_characteristic(void)
{
    struct gattc_read_cmd *cmd = KE_MSG_ALLOC(GATTC_READ_CMD, KE_BUILD_ID(TASK_GATTC, connection),
                                              TASK_APP, gattc_read_cmd);
    state = READING;
    got_read = false;
    cmd->operation = GATTC_READ;
    cmd->nb = 1;
    cmd->seq_num = ++gatt_seq;
    cmd->req.simple.handle = value_handle;
    cmd->req.simple.offset = 0;
    cmd->req.simple.length = 0;
    KE_MSG_SEND(cmd);
    arm_timer(GATT_MS);
}
#endif

#ifdef ESL_BLE_TILE
static void disconnect_for_gatt_error(void)
{
    tile_rx_reset(&tile_rx);
    state = DISCONNECTING;
    app_easy_gap_disconnect(connection);
    arm_timer(DISCONNECT_MS);
}

static void exchange_tile_mtu(void)
{
    struct gattc_exc_mtu_cmd *cmd = KE_MSG_ALLOC(GATTC_EXC_MTU_CMD,
        KE_BUILD_ID(TASK_GATTC, connection), TASK_APP, gattc_exc_mtu_cmd);
    state = EXCHANGE_MTU;
    cmd->operation = GATTC_MTU_EXCH;
    cmd->seq_num = ++gatt_seq;
    KE_MSG_SEND(cmd);
    arm_timer(GATT_MS);
}

static void register_tile_events(void)
{
    struct gattc_reg_to_peer_evt_cmd *cmd = KE_MSG_ALLOC(GATTC_REG_TO_PEER_EVT_CMD,
        KE_BUILD_ID(TASK_GATTC, connection), TASK_APP, gattc_reg_to_peer_evt_cmd);
    state = REGISTER_TILE;
    cmd->operation = GATTC_REGISTER;
    cmd->seq_num = ++gatt_seq;
    cmd->start_hdl = value_handle;
    cmd->end_hdl = value_handle;
    KE_MSG_SEND(cmd);
    arm_timer(GATT_MS);
}

static void subscribe_tile(void)
{
    struct gattc_write_cmd *cmd = KE_MSG_ALLOC_DYN(GATTC_WRITE_CMD,
        KE_BUILD_ID(TASK_GATTC, connection), TASK_APP, gattc_write_cmd, 2);
    state = SUBSCRIBE_TILE;
    cmd->operation = GATTC_WRITE;
    cmd->auto_execute = true;
    cmd->seq_num = ++gatt_seq;
    cmd->handle = cccd_handle;
    cmd->offset = 0;
    cmd->length = 2;
    cmd->cursor = 0;
    cmd->value[0] = 2;
    cmd->value[1] = 0;
    KE_MSG_SEND(cmd);
    arm_timer(GATT_MS);
}

static void receive_tile(const struct gattc_event_req_ind *ind)
{
    if ((state != TILE_STREAM && state != SUBSCRIBE_TILE) || ind->handle != value_handle)
        return;

    tile_result_t result = tile_rx_feed(&tile_rx, ind->value, ind->length);
    if (result == TILE_READY)
    {
        const unsigned columns = LCD_WIDTH / 16U;
        const unsigned x = (tile_rx.tile_index % columns) * 16U;
        const unsigned y = (tile_rx.tile_index / columns) * 16U;
        st7789_set_window(x, y, x + 15U, y + 15U);
        st7789_write_pixels(tile_rx.pixels, 256);
        con_kv("[tile] wrote index", tile_rx.tile_index);
    }
    else if (result == TILE_INVALID)
        con_str("[tile] invalid fragment or CRC\r\n");
}
#endif

void central_connected(uint8_t conidx, const struct gapc_connection_req_ind *param)
{
    if (conidx == GAP_INVALID_CONIDX)
    {
        retry();
        return;
    }
    bool expected = state == CONNECTING || state == CANCELING_CONNECT;
    connection = conidx;
    connection_handle = param->conhdl;
    if (!expected)
    {
        state = DISCONNECTING;
        app_easy_gap_disconnect(connection);
        arm_timer(DISCONNECT_MS);
        return;
    }

#ifndef ESL_BLE_TILE
    retry_ms = RETRY_MIN_MS;
#endif
    con_kv("[central] connected handle", connection_handle);
#ifdef ESL_BLE_TILE
    con_kv("[perf] initial interval us", param->con_interval * 1250U);
    con_kv("[perf] initial latency", param->con_latency);
#endif
    svc_start = 0;
    svc_end = 0;
    value_handle = 0;
#ifdef ESL_BLE_TILE
    tile_rx_reset(&tile_rx);
    cccd_handle = 0;
    next_char_decl = 0;
    descriptor_end = 0;
    exchange_tile_mtu();
#else
    state = DISCOVER_SVC;
    discover(GATTC_DISC_BY_UUID_SVC, 1, 0xffff, target_service_uuid, service_uuid_len);
#endif
}

void central_disconnected(const struct gapc_disconnect_ind *param)
{
    if (connection == GAP_INVALID_CONIDX || param->conhdl != connection_handle)
        return;
    connection = GAP_INVALID_CONIDX;
#ifdef ESL_BLE_TILE
    tile_rx_reset(&tile_rx);
#endif
    log_status("[central] disconnected reason=", param->reason);
    retry();
}

static void deadline(void)
{
    timer = EASY_TIMER_INVALID_TIMER;
    switch (state)
    {
    case CENTRAL_BACKOFF:
        central_scan_start();
        break;
    case SCANNING:
        con_str("[central] no target before scan timeout\r\n");
        stop_scan();
        break;
    case CONNECTING:
        con_str("[central] connect timeout\r\n");
        state = CANCELING_CONNECT;
        app_easy_gap_scan_stop(); /* SDK sends GAPM_CANCEL for either air operation. */
        arm_timer(CANCEL_MS);
        break;
    case DISCOVER_SVC:
    case DISCOVER_CHAR:
    case READING:
#ifdef ESL_BLE_TILE
    case EXCHANGE_MTU:
    case DISCOVER_CCCD:
    case REGISTER_TILE:
    case SUBSCRIBE_TILE:
#endif
        con_str("[central] GATT timeout, disconnecting\r\n");
        state = DISCONNECTING;
        app_easy_gap_disconnect(connection);
        arm_timer(DISCONNECT_MS);
        break;
    default:
        restart();
        break;
    }
}

static void gatt_complete(const struct gattc_cmp_evt *evt)
{
    if (evt->seq_num != gatt_seq)
        return;
    const bool discovery_done = evt->status == ATT_ERR_NO_ERROR || evt->status == ATT_ERR_ATTRIBUTE_NOT_FOUND;
#ifdef ESL_BLE_TILE
    if (state == EXCHANGE_MTU && evt->operation == GATTC_MTU_EXCH)
    {
        log_status("[tile] MTU exchange status=", evt->status);
        state = DISCOVER_SVC;
        discover(GATTC_DISC_BY_UUID_SVC, 1, 0xffff, target_service_uuid, service_uuid_len);
        return;
    }
    if (state == DISCOVER_CCCD && evt->operation == GATTC_DISC_DESC_CHAR)
    {
        if (discovery_done && cccd_handle != 0)
            register_tile_events();
        else
            disconnect_for_gatt_error();
        return;
    }
    if (state == REGISTER_TILE && evt->operation == GATTC_REGISTER)
    {
        if (evt->status == ATT_ERR_NO_ERROR)
            subscribe_tile();
        else
            disconnect_for_gatt_error();
        return;
    }
    if (state == SUBSCRIBE_TILE && evt->operation == GATTC_WRITE)
    {
        if (evt->status == ATT_ERR_NO_ERROR)
        {
            stop_timer();
            state = TILE_STREAM;
            retry_ms = RETRY_MIN_MS;
            con_str("[tile] stream ready\r\n");
        }
        else
            disconnect_for_gatt_error();
        return;
    }
#endif
    if (state == DISCOVER_SVC && evt->operation == GATTC_DISC_BY_UUID_SVC)
    {
        if (discovery_done && svc_start != 0 && svc_end >= svc_start)
        {
            con_str("[central] service found range=");
            con_hex(svc_start, 4);
            con_str("-");
            con_hex(svc_end, 4);
            con_nl();
            state = DISCOVER_CHAR;
#ifdef ESL_BLE_TILE
            discover(GATTC_DISC_ALL_CHAR, svc_start, svc_end, NULL, 0);
#else
            discover(GATTC_DISC_BY_UUID_CHAR, svc_start, svc_end, char_uuid, sizeof(char_uuid));
#endif
            return;
        }
        log_status("[central] service not found or discovery failed status=", evt->status);
    }
#ifdef ESL_BLE_TILE
    else if (state == DISCOVER_CHAR && evt->operation == GATTC_DISC_ALL_CHAR)
    {
        descriptor_end = next_char_decl ? next_char_decl - 1U : svc_end;
        if (discovery_done && value_handle && value_handle < descriptor_end &&
            (char_properties & ATT_CHAR_PROP_IND))
        {
            state = DISCOVER_CCCD;
            discover(GATTC_DISC_DESC_CHAR, value_handle + 1U, descriptor_end, NULL, 0);
            return;
        }
        log_status("[tile] indication characteristic unavailable, status=", evt->status);
    }
#else
    else if (state == DISCOVER_CHAR && evt->operation == GATTC_DISC_BY_UUID_CHAR)
    {
        if (discovery_done && value_handle != 0)
        {
            con_str("[central] characteristic found value_handle=");
            con_hex(value_handle, 4);
            log_status(" properties=", char_properties);
            if (char_properties & ATT_CHAR_PROP_RD)
            {
                read_characteristic();
                return;
            }
            con_str("[central] characteristic has no Read property\r\n");
        }
        else
            log_status("[central] characteristic not found or discovery failed status=", evt->status);
    }
    else if (state == READING && evt->operation == GATTC_READ)
    {
        if (evt->status == ATT_ERR_NO_ERROR && got_read)
        {
            con_kv("[central] read length", read_length);
            con_str("[central] read bytes:");
            for (unsigned i = 0; i < read_length && i < sizeof(read_value); ++i)
            {
                con_str(" ");
                con_hex(read_value[i], 2);
            }
            con_nl();
        }
        else
            log_status("[central] read failed or no value returned status=", evt->status);
    }
#endif
    else
        return;

#ifdef ESL_BLE_TILE
    disconnect_for_gatt_error();
#else
    stop_timer();
    state = LINK_UP;
    con_str("[central] link up\r\n");
#endif
}

void central_catch_rest(ke_msg_id_t id, const void *param, ke_task_id_t dest, ke_task_id_t src)
{
    if (id == GAPM_CMP_EVT)
    {
        const struct gapm_cmp_evt *evt = param;
        if (state == CANCELING_CONNECT && evt->operation == GAPM_CANCEL && evt->status == GAP_ERR_COMMAND_DISALLOWED)
        {
            con_str("[central] no pending connection to cancel\r\n");
            retry();
        }
        return;
    }
    if (connection == GAP_INVALID_CONIDX || KE_TYPE_GET(src) != TASK_GATTC || KE_IDX_GET(src) != connection)
        return;

    switch (id)
    {
    case GATTC_DISC_SVC_IND:
    {
        const struct gattc_disc_svc_ind *ind = param;
        if (state == DISCOVER_SVC && svc_start == 0 && ind->start_hdl != 0 &&
            ind->end_hdl >= ind->start_hdl && ind->uuid_len == service_uuid_len &&
            !memcmp(ind->uuid, target_service_uuid, service_uuid_len))
        {
            svc_start = ind->start_hdl;
            svc_end = ind->end_hdl;
        }
        break;
    }
    case GATTC_DISC_CHAR_IND:
    {
        const struct gattc_disc_char_ind *ind = param;
        if (state == DISCOVER_CHAR && value_handle == 0 && ind->pointer_hdl > svc_start &&
            ind->pointer_hdl <= svc_end && ind->uuid_len == sizeof(char_uuid) &&
            !memcmp(ind->uuid, char_uuid, sizeof(char_uuid)))
        {
            value_handle = ind->pointer_hdl;
            char_properties = ind->prop;
        }
#ifdef ESL_BLE_TILE
        else if (state == DISCOVER_CHAR && value_handle != 0 &&
                 ind->attr_hdl > value_handle && ind->attr_hdl <= svc_end &&
                 (next_char_decl == 0 || ind->attr_hdl < next_char_decl))
            next_char_decl = ind->attr_hdl;
#endif
        break;
    }
#ifdef ESL_BLE_TILE
    case GATTC_DISC_CHAR_DESC_IND:
    {
        const struct gattc_disc_char_desc_ind *ind = param;
        if (state == DISCOVER_CCCD && cccd_handle == 0 &&
            ind->attr_hdl > value_handle && ind->attr_hdl <= descriptor_end &&
            ind->uuid_len == ATT_UUID_16_LEN && ind->uuid[0] == 0x02 && ind->uuid[1] == 0x29)
            cccd_handle = ind->attr_hdl;
        break;
    }
    case GATTC_MTU_CHANGED_IND:
        con_kv("[tile] ATT MTU", ((const struct gattc_mtu_changed_ind *)param)->mtu);
        break;
#else
    case GATTC_READ_IND:
    {
        const struct gattc_read_ind *ind = param;
        if (state == READING && ind->handle == value_handle && ind->offset == 0)
        {
            read_length = ind->length;
            memcpy(read_value, ind->value, read_length < sizeof(read_value) ? read_length : sizeof(read_value));
            got_read = true;
        }
        break;
    }
#endif
    case GATTC_CMP_EVT:
        gatt_complete(param);
        break;
    case GATTC_EVENT_REQ_IND:
    {
        const struct gattc_event_req_ind *ind = param;
#ifdef ESL_BLE_TILE
        receive_tile(ind);
#endif
        struct gattc_event_cfm *cfm = KE_MSG_ALLOC(GATTC_EVENT_CFM, src, dest, gattc_event_cfm);
        cfm->handle = ind->handle;
        KE_MSG_SEND(cfm);
        break;
    }
    default:
        break;
    }
}
