// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"
#include "ronda_state.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t ronda_ui_init(lv_display_t *display, uint16_t *cam_buf, int cam_w, int cam_h);

/* Thread-safe async calls usable from Wi-Fi, HTTP, Camera, and Button tasks */
void ronda_ui_request_refresh(void);
void ronda_ui_notify_camera_frame(void);
void ronda_ui_toggle_settings_from_button(void);

#ifdef __cplusplus
}
#endif
