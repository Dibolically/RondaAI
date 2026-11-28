// SPDX-License-Identifier: Apache-2.0
#include "ronda_cam.h"

#include <inttypes.h>
#include <string.h>

#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_enc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include "mosaico_module_camera.h"
#include "ronda_net.h"
#include "ronda_state.h"
#include "ronda_ui.h"

static const char *TAG = "ronda_cam";

/* 640 -> 480 is an exact 3/4 hardware PPA scale step verified on OV3640 & SC101IOT */
#define PREVIEW_CROP_SIZE         640U
#define PREVIEW_BUFFER_ALIGNMENT  128U
#define MAX_JPEG_WORK_SIZE        (160 * 1024)
#define PREVIEW_UPLOAD_PERIOD_MS  1200U
#define SNAP_JPEG_QUALITY         80
#define PREVIEW_JPEG_QUALITY      58
#define CAPTURE_FAILURE_LIMIT     3U

static ppa_client_handle_t s_ppa;
static uint16_t *s_ppa_buffer;
static size_t s_ppa_buffer_size;
static uint8_t *s_jpeg_work_buf;
static mosaico_camera_handle_t s_camera;

static volatile bool s_cam_active;
static volatile bool s_snap_requested;

static size_t align_up(size_t value, size_t alignment)
{
    return (value + alignment - 1U) & ~(alignment - 1U);
}

static uint32_t align_down_even(uint32_t value)
{
    return value & ~1U;
}

static void camera_close_all(void)
{
    if (!s_camera) {
        return;
    }
    ESP_LOGI(TAG, "Releasing camera module cleanly");
    (void)mosaico_camera_stop_stream(s_camera);
    (void)mosaico_camera_close(s_camera);
    (void)mosaico_camera_del(s_camera);
    s_camera = NULL;
    ronda_state_set_camera(false, "Standby");
}

static esp_err_t camera_try_open(void)
{
    mosaico_camera_config_t cfg = MOSAICO_CAMERA_DEFAULT_CONFIG();
    cfg.pixel_format = V4L2_PIX_FMT_UYVY;
    cfg.discovery_timeout_ms = 1000;

    esp_err_t ret = mosaico_camera_new(&cfg, &s_camera);
    if (ret == ESP_OK) {
        ret = mosaico_camera_open(s_camera);
    }
    if (ret == ESP_OK) {
        ret = mosaico_camera_start_stream(s_camera);
    }
    if (ret != ESP_OK) {
        if (s_camera) {
            (void)mosaico_camera_del(s_camera);
            s_camera = NULL;
        }
        return ret;
    }
    return ESP_OK;
}

static esp_err_t convert_frame_ppa(const mosaico_camera_frame_t *frame)
{
    if (!frame || !frame->data) {
        return ESP_ERR_INVALID_ARG;
    }
    if (frame->pixel_format != V4L2_PIX_FMT_UYVY) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (frame->width < PREVIEW_CROP_SIZE || frame->height < PREVIEW_CROP_SIZE) {
        return ESP_ERR_INVALID_SIZE;
    }
    const uint32_t bytes_per_line = frame->bytes_per_line ? frame->bytes_per_line : frame->width * 2U;
    if ((bytes_per_line % 2U) != 0) {
        return ESP_ERR_INVALID_SIZE;
    }

    ESP_RETURN_ON_ERROR(
        esp_cache_msync((void *)frame->data, frame->size,
                        ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE),
        TAG, "invalidate camera frame cache");
    ESP_RETURN_ON_ERROR(
        esp_cache_msync(s_ppa_buffer, s_ppa_buffer_size, ESP_CACHE_MSYNC_FLAG_DIR_C2M),
        TAG, "clean PPA buffer cache");

    const ppa_srm_oper_config_t op = {
        .in = {
            .buffer = frame->data,
            .pic_w = bytes_per_line / 2U,
            .pic_h = frame->height,
            .block_w = PREVIEW_CROP_SIZE,
            .block_h = PREVIEW_CROP_SIZE,
            .block_offset_x = align_down_even((frame->width - PREVIEW_CROP_SIZE) / 2U),
            .block_offset_y = align_down_even((frame->height - PREVIEW_CROP_SIZE) / 2U),
            .srm_cm = PPA_SRM_COLOR_MODE_YUV422_UYVY,
            .yuv_range = PPA_COLOR_RANGE_LIMIT,
            .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601,
        },
        .out = {
            .buffer = s_ppa_buffer,
            .buffer_size = s_ppa_buffer_size,
            .pic_w = RONDA_CAM_FRAME_W,
            .pic_h = RONDA_CAM_FRAME_H,
            .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
        },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_270,
        .scale_x = (float)RONDA_CAM_FRAME_W / (float)PREVIEW_CROP_SIZE,
        .scale_y = (float)RONDA_CAM_FRAME_H / (float)PREVIEW_CROP_SIZE,
        .mirror_x = false,
        .mirror_y = true,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };

    ESP_RETURN_ON_ERROR(ppa_do_scale_rotate_mirror(s_ppa, &op), TAG, "PPA SRM failed");
    ESP_RETURN_ON_ERROR(
        esp_cache_msync(s_ppa_buffer, s_ppa_buffer_size,
                        ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE),
        TAG, "invalidate PPA output cache");
    return ESP_OK;
}

static esp_err_t encode_rgb565_to_jpeg(uint8_t quality, int *out_size)
{
    jpeg_enc_config_t enc_cfg = DEFAULT_JPEG_ENC_CONFIG();
    enc_cfg.width = RONDA_CAM_FRAME_W;
    enc_cfg.height = RONDA_CAM_FRAME_H;
    enc_cfg.src_type = JPEG_PIXEL_FORMAT_RGB565_LE;
    enc_cfg.subsampling = JPEG_SUBSAMPLE_420;
    enc_cfg.quality = quality;

    jpeg_enc_handle_t encoder = NULL;
    jpeg_error_t jret = jpeg_enc_open(&enc_cfg, &encoder);
    if (jret != JPEG_ERR_OK || !encoder) {
        return ESP_FAIL;
    }

    const int in_size = RONDA_CAM_FRAME_W * RONDA_CAM_FRAME_H * 2;
    jret = jpeg_enc_process(encoder, (const uint8_t *)s_ppa_buffer, in_size,
                            s_jpeg_work_buf, MAX_JPEG_WORK_SIZE, out_size);
    jpeg_enc_close(encoder);
    if (jret != JPEG_ERR_OK || *out_size <= 0) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void ronda_cam_task(void *arg)
{
    (void)arg;
    TickType_t last_preview_upload = 0;
    uint32_t consecutive_failures = 0;
    bool restart_tried = false;

    while (true) {
        if (!s_cam_active) {
            if (s_camera) {
                camera_close_all();
            }
            s_snap_requested = false;
            consecutive_failures = 0;
            restart_tried = false;
            vTaskDelay(pdMS_TO_TICKS(80));
            continue;
        }

        /* Open camera on entry to Camera screen */
        if (!s_camera) {
            ronda_state_set_camera(false, "Starting Camera...");
            ronda_ui_request_refresh();

            esp_err_t open_ret = camera_try_open();
            if (open_ret != ESP_OK) {
                ESP_LOGW(TAG, "Camera not detected on Left H2 (%s)", esp_err_to_name(open_ret));
                ronda_state_set_camera(false, "Plug Camera into Left H2");
                if (s_snap_requested) {
                    s_snap_requested = false;
                    ronda_state_set_scan_result("No Camera Module", "Plug Camera into Left H2 slot", "OFFLINE");
                }
                ronda_ui_request_refresh();

                /* Retry periodically while staying responsive to Back/AI button */
                for (int i = 0; i < 15 && s_cam_active; ++i) {
                    vTaskDelay(pdMS_TO_TICKS(100));
                }
                continue;
            }

            ESP_LOGI(TAG, "Onboard camera streaming live on Left H2");
            consecutive_failures = 0;
            restart_tried = false;
            last_preview_upload = xTaskGetTickCount();
            ronda_state_set_camera(true, "LIVE");
            ronda_ui_request_refresh();
        }

        /* Grab live frame */
        mosaico_camera_frame_t frame = {0};
        esp_err_t ret = mosaico_camera_get_frame(s_camera, &frame);
        if (ret == ESP_ERR_INVALID_SIZE) {
            continue;
        }
        if (ret != ESP_OK) {
            consecutive_failures++;
            if (consecutive_failures >= CAPTURE_FAILURE_LIMIT) {
                if (!restart_tried) {
                    ESP_LOGW(TAG, "Restarting camera stream after failures (%s)", esp_err_to_name(ret));
                    restart_tried = true;
                    consecutive_failures = 0;
                    if (mosaico_camera_restart(s_camera) != ESP_OK) {
                        camera_close_all();
                    }
                } else {
                    ESP_LOGW(TAG, "Camera stream lost; reopening");
                    camera_close_all();
                }
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        consecutive_failures = 0;
        restart_tried = false;

        if (!s_cam_active) {
            (void)mosaico_camera_return_frame(s_camera, &frame);
            continue;
        }

        const size_t expected_size = (size_t)frame.width * frame.height * 2U;
        if (frame.size >= expected_size) {
            ret = convert_frame_ppa(&frame);
        } else {
            ret = ESP_ERR_INVALID_SIZE;
        }
        (void)mosaico_camera_return_frame(s_camera, &frame);

        if (ret != ESP_OK) {
            continue;
        }

        /* Refresh LVGL camera canvas */
        ronda_ui_notify_camera_frame();

        /* High-priority SNAP & SCAN request */
        if (s_snap_requested) {
            s_snap_requested = false;
            ronda_state_set_scan_progress(true, "Scanning Malaysian Law...");
            ronda_ui_request_refresh();

            int jpeg_size = 0;
            if (encode_rgb565_to_jpeg(SNAP_JPEG_QUALITY, &jpeg_size) == ESP_OK) {
                (void)ronda_net_submit_snap_jpeg(s_jpeg_work_buf, (size_t)jpeg_size);
                last_preview_upload = xTaskGetTickCount();
            } else {
                ronda_state_set_scan_result("Encode Failed", "Could not compress JPEG evidence", "ERROR");
                ronda_state_set_camera(true, "LIVE");
                ronda_ui_request_refresh();
            }
            continue;
        }

        /* Stream live preview JPEG to localhost:3000 every ~1.2s */
        TickType_t now = xTaskGetTickCount();
        if ((now - last_preview_upload) >= pdMS_TO_TICKS(PREVIEW_UPLOAD_PERIOD_MS)) {
            ronda_state_t st;
            ronda_state_get(&st);
            if (st.wifi_connected && !st.scan_in_progress && !ronda_net_is_preview_busy()) {
                int jpeg_size = 0;
                if (encode_rgb565_to_jpeg(PREVIEW_JPEG_QUALITY, &jpeg_size) == ESP_OK) {
                    (void)ronda_net_submit_preview_jpeg(s_jpeg_work_buf, (size_t)jpeg_size);
                }
            }
            last_preview_upload = now;
        }
    }
}

esp_err_t ronda_cam_init(void)
{
    s_ppa_buffer_size = align_up(
        (size_t)RONDA_CAM_FRAME_W * RONDA_CAM_FRAME_H * sizeof(uint16_t),
        PREVIEW_BUFFER_ALIGNMENT);

    s_ppa_buffer = heap_caps_aligned_calloc(
        PREVIEW_BUFFER_ALIGNMENT, 1, s_ppa_buffer_size,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    s_jpeg_work_buf = heap_caps_malloc(MAX_JPEG_WORK_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ppa_buffer || !s_jpeg_work_buf) {
        ESP_LOGE(TAG, "Allocate camera PSRAM buffers failed");
        return ESP_ERR_NO_MEM;
    }

    const ppa_client_config_t ppa_cfg = {
        .oper_type = PPA_OPERATION_SRM,
        .max_pending_trans_num = 1,
    };
    ESP_RETURN_ON_ERROR(ppa_register_client(&ppa_cfg, &s_ppa), TAG, "register PPA SRM client");

    BaseType_t ok = xTaskCreate(ronda_cam_task, "ronda_cam", 8192, NULL, 4, NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Camera subsystem initialized (on-demand Left H2)");
    return ESP_OK;
}

uint16_t *ronda_cam_get_buffer(void)
{
    return s_ppa_buffer;
}

void ronda_cam_set_active(bool active)
{
    s_cam_active = active;
}

void ronda_cam_request_snap(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.camera_ready) {
        ronda_state_set_scan_result("Camera Not Connected", "Plug Camera into Left H2 slot", "OFFLINE");
        ronda_ui_request_refresh();
        return;
    }
    if (st.scan_in_progress) {
        return;
    }
    s_snap_requested = true;
}
