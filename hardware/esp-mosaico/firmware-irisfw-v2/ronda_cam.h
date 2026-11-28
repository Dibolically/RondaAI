// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RONDA_CAM_FRAME_W  480
#define RONDA_CAM_FRAME_H  480

esp_err_t ronda_cam_init(void);
uint16_t *ronda_cam_get_buffer(void);
void ronda_cam_set_active(bool active);
void ronda_cam_request_snap(void);

#ifdef __cplusplus
}
#endif
