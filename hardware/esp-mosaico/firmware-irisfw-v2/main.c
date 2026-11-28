// SPDX-License-Identifier: Apache-2.0
#include "bsp/display.h"
#include "bsp/esp_mosaico.h"
#include "esp_check.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "nvs_flash.h"
#include "ronda_cam.h"
#include "ronda_net.h"
#include "ronda_state.h"
#include "ronda_ui.h"

static const char *TAG = "ronda_ai";
static button_handle_t s_buttons[BSP_BUTTON_NUM];

static void ai_button_click_cb(void *button_handle, void *user_data)
{
    (void)button_handle;
    (void)user_data;
    ronda_ui_toggle_settings_from_button();
}

static void init_ai_button(void)
{
    int btn_cnt = 0;
    esp_err_t err = bsp_iot_button_create(s_buttons, &btn_cnt, BSP_BUTTON_NUM);
    if (err != ESP_OK || btn_cnt <= BSP_BUTTON_AI || !s_buttons[BSP_BUTTON_AI]) {
        ESP_LOGW(TAG, "AI button init failed (%s)", esp_err_to_name(err));
        return;
    }
    err = iot_button_register_cb(s_buttons[BSP_BUTTON_AI], BUTTON_SINGLE_CLICK,
                                 NULL, ai_button_click_cb, NULL);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Register AI button callback failed (%s)", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "Physical AI button ready on GPIO%d (toggles Settings <-> Main Menu)",
             BSP_BUTTON_AI_GPIO);
}

void app_main(void)
{
    /* 1. Preserve retained Recovery / ESP-Iris .irisfw contract FIRST! */
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    iris_ota_support_start();

    ESP_LOGI(TAG, "Starting %s (%s)", RONDA_FIRMWARE_LABEL, RONDA_HARDWARE_LABEL);

    /* 2. Shared app state, NVS settings, haptic motor & ES8311 speaker codec */
    ESP_ERROR_CHECK(ronda_state_init());
    char active_url[128];
    ronda_state_get_server_url(active_url, sizeof(active_url));
    ESP_LOGI(TAG, "Active RondaAI Server URL: %s", active_url);
    (void)ronda_audio_init();

    /* 3. Camera PSRAM buffers + PPA client (camera sensor opens on-demand on Screen 2) */
    ESP_ERROR_CHECK(ronda_cam_init());

    /* 4. 480x480 CO5300 AMOLED + CST9217 Touch + LVGL 9.5 */
    bsp_display_config_t display_cfg = BSP_DISPLAY_DEFAULT_CONFIG();
    display_cfg.enable_touch = true;
    lv_display_t *display = bsp_display_start_with_config(&display_cfg);
    if (!display) {
        ESP_LOGE(TAG, "Display start failed; Recovery RPC remains active");
        return;
    }
    (void)bsp_display_brightness_set(100);

    ESP_ERROR_CHECK(ronda_ui_init(display, ronda_cam_get_buffer(),
                                  RONDA_CAM_FRAME_W, RONDA_CAM_FRAME_H));

    /* 5. Physical AI button (GPIO7) -> toggles Settings <-> Main Menu */
    init_ai_button();

    /* 6. Wi-Fi auto-connect (Vibe Mode NVS + STA fallback) + RondaAI HTTP sync */
    esp_err_t net_err = ronda_net_start();
    if (net_err != ESP_OK) {
        ESP_LOGW(TAG, "Networking init failed (%s); UI & Recovery remain active",
                 esp_err_to_name(net_err));
    }

    ESP_LOGI(TAG, "RondaAI IoT v2.0 ready");
}
