/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_PERIPHERAL_CALLBACK_CONFIG_H
#define ESL_PERIPHERAL_CALLBACK_CONFIG_H
#include "app_callback.h"
#include "app_default_handlers.h"
#include "app_prf_types.h"
void panel_init(void);
void panel_register(void);
void panel_adv_complete(uint8_t status);
void panel_device_name(struct app_device_name *name);
void panel_identity(struct bd_addr *addr);
void panel_connected(uint8_t conidx, const struct gapc_connection_req_ind *param);
void panel_disconnected(const struct gapc_disconnect_ind *param);
void panel_message(ke_msg_id_t id, const void *param, ke_task_id_t dest, ke_task_id_t src);
#ifdef ESL_PANEL_PERF
void panel_data_length(uint8_t conidx, struct gapc_le_pkt_size_ind *param);
#endif
static const struct app_callbacks user_app_callbacks = {
#ifdef ESL_PANEL_PERF
    .app_on_data_length_change = panel_data_length,
#endif
    .app_on_set_dev_config_complete = panel_register,
    .app_on_adv_undirect_complete = panel_adv_complete,
    .app_on_generate_static_random_addr = panel_identity,
    .app_on_connection = panel_connected,
    .app_on_disconnect = panel_disconnected,
    .app_on_get_dev_name = panel_device_name,
    .app_on_get_dev_appearance = default_app_on_get_dev_appearance,
};
static const struct arch_main_loop_callbacks user_app_main_loop_callbacks = {
    .app_on_init = panel_init,
};
static const struct default_app_operations user_default_app_operations = {0};
static const struct prf_func_callbacks user_prf_funcs[] = {{ TASK_ID_INVALID, NULL, NULL }};
#define app_process_catch_rest_cb panel_message
#endif
