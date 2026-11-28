// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "ronda_state.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t ronda_net_start(void);
void ronda_net_reconnect(void);
void ronda_net_toggle_setup_ap(void);

/* Asynchronous commands queued onto the background HTTP worker (never blocks LVGL) */
void ronda_net_request_sync_device(void);
void ronda_net_request_poll(void);
void ronda_net_request_ai_toggle(bool enabled);
void ronda_net_request_explain_owner(void);
void ronda_net_request_toggle_checklist(int item_index, ronda_chk_status_t status);

/* Snap-only high-res JPEG submission (dedicated Wi-Fi / TLS upload on SNAP & SCAN) */
bool ronda_net_submit_snap_jpeg(const uint8_t *jpeg_data, size_t jpeg_size);

#ifdef __cplusplus
}
#endif
