/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_CENTRAL_CALLBACK_CONFIG_H
#define ESL_CENTRAL_CALLBACK_CONFIG_H

#include "app_callback.h"
#include "app_default_handlers.h"
#include "app_prf_types.h"

void central_init(void);
void central_scan_start(void);
void central_scan_complete(uint8_t status);
void central_report(const struct gapm_adv_report_ind *param);
void central_connect_failed(void);
void central_connected(uint8_t conidx, const struct gapc_connection_req_ind *param);
void central_disconnected(const struct gapc_disconnect_ind *param);
void central_catch_rest(ke_msg_id_t id, const void *param, ke_task_id_t dest, ke_task_id_t src);

static const struct app_callbacks user_app_callbacks = {
    .app_on_set_dev_config_complete = central_scan_start,
    .app_on_scanning_completed = central_scan_complete,
    .app_on_adv_report_ind = central_report,
    .app_on_connect_failed = central_connect_failed,
    .app_on_connection = central_connected,
    .app_on_disconnect = central_disconnected,
    .app_on_get_dev_name = default_app_on_get_dev_name,
    .app_on_get_dev_appearance = default_app_on_get_dev_appearance,
    .app_on_get_dev_slv_pref_params = default_app_on_get_dev_slv_pref_params,
    .app_on_set_dev_info = default_app_on_set_dev_info,
    .app_on_update_params_request = default_app_update_params_request,
};

static const struct arch_main_loop_callbacks user_app_main_loop_callbacks = {
    .app_on_init = central_init,
};

static const struct default_app_operations user_default_app_operations = {0};
static const struct prf_func_callbacks user_prf_funcs[] = {
    { TASK_ID_INVALID, NULL, NULL },
};

#define app_process_catch_rest_cb central_catch_rest
#endif
