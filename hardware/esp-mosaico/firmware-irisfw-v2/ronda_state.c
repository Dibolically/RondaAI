// SPDX-License-Identifier: Apache-2.0
#include "ronda_state.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "bsp/esp_mosaico.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include "nvs.h"

#define RONDA_NVS_NAMESPACE "ronda_cfg"

static const char *TAG = "ronda_state";

const ronda_checklist_meta_t RONDA_CHECKLIST_META[RONDA_CHECKLIST_COUNT] = {
    { .id = "licence_premise",    .label = "Premise Licence" },
    { .id = "signboard_ads",      .label = "Signboard & Ads" },
    { .id = "food_hygiene",       .label = "Food Hygiene" },
    { .id = "drainage_grease",    .label = "Drainage & Grease" },
    { .id = "staff_ty2",          .label = "Staff TY2 & Attire" },
    { .id = "safety_obstruction", .label = "Fire & Obstruction" },
};

const ronda_lang_meta_t RONDA_LANG_META[RONDA_LANG_COUNT] = {
    { .code = "EN", .name = "English",       .display = "English (EN)" },
    { .code = "BM", .name = "Bahasa Melayu", .display = "Bahasa Melayu (BM)" },
    { .code = "ZH", .name = "Mandarin",      .display = "Mandarin (ZH)" },
    { .code = "TA", .name = "Tamil",         .display = "Tamil (TA)" },
};

static SemaphoreHandle_t s_lock;
static ronda_state_t s_state;
static esp_codec_dev_handle_t s_speaker;
static bool s_speaker_ready;
static TimerHandle_t s_haptic_timer;

static void lock_state(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock_state(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static void nvs_load_app_settings(uint8_t *volume, uint8_t *lang_idx)
{
    nvs_handle_t handle;
    if (nvs_open(RONDA_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t v = *volume;
    uint8_t l = *lang_idx;
    if (nvs_get_u8(handle, "volume", &v) == ESP_OK && v <= 100) {
        *volume = v;
    }
    if (nvs_get_u8(handle, "lang_idx", &l) == ESP_OK && l < RONDA_LANG_COUNT) {
        *lang_idx = l;
    }
    nvs_close(handle);
}

static void nvs_save_app_settings(uint8_t volume, uint8_t lang_idx)
{
    nvs_handle_t handle;
    if (nvs_open(RONDA_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    (void)nvs_set_u8(handle, "volume", volume);
    (void)nvs_set_u8(handle, "lang_idx", lang_idx);
    (void)nvs_commit(handle);
    nvs_close(handle);
}

static void haptic_timer_cb(TimerHandle_t timer)
{
    (void)timer;
    (void)bsp_motor_set(false);
}

esp_err_t ronda_state_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_state, 0, sizeof(s_state));
    s_state.active_screen = RONDA_SCREEN_MAIN;
    s_state.volume = 70;
    s_state.lang_idx = 0; /* EN */
    strlcpy(s_state.wifi_ip, "Not Connected", sizeof(s_state.wifi_ip));
    strlcpy(s_state.wifi_ssid, "Unconfigured", sizeof(s_state.wifi_ssid));
    strlcpy(s_state.banner, "Ready for premises inspection", sizeof(s_state.banner));
    strlcpy(s_state.subtext, "Tap Snap Evidence or toggle Agora AI", sizeof(s_state.subtext));
    strlcpy(s_state.camera_status, "Starting Camera...", sizeof(s_state.camera_status));

    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(s_state.mac_str, sizeof(s_state.mac_str),
                 "%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        strlcpy(s_state.mac_str, "00:00:00:00:00:00", sizeof(s_state.mac_str));
    }

    nvs_load_app_settings(&s_state.volume, &s_state.lang_idx);

    (void)bsp_motor_init();
    s_haptic_timer = xTimerCreate("haptic_off", pdMS_TO_TICKS(30), pdFALSE, NULL, haptic_timer_cb);

    ESP_LOGI(TAG, "State initialized: MAC=%s vol=%u%% lang=%s",
             s_state.mac_str, s_state.volume, RONDA_LANG_META[s_state.lang_idx].code);
    return ESP_OK;
}

esp_err_t ronda_audio_init(void)
{
    s_speaker = bsp_audio_codec_speaker_init();
    if (!s_speaker) {
        ESP_LOGW(TAG, "ES8311 speaker codec unavailable; volume slider runs in sync-only mode");
        s_speaker_ready = false;
        return ESP_FAIL;
    }

    esp_codec_dev_sample_info_t sample_info = {
        .sample_rate = BSP_AUDIO_DEFAULT_SAMPLE_RATE,
        .bits_per_sample = BSP_AUDIO_DEFAULT_BITS_PER_SAMPLE,
        .channel = BSP_AUDIO_DEFAULT_CHANNELS,
        .channel_mask = 0,
    };
    int ret = esp_codec_dev_open(s_speaker, &sample_info);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "Open ES8311 speaker failed (%d)", ret);
        s_speaker_ready = false;
        return ESP_FAIL;
    }

    s_speaker_ready = true;
    ronda_audio_apply_volume(s_state.volume);
    ESP_LOGI(TAG, "ES8311 speaker ready (vol=%u%%)", s_state.volume);
    return ESP_OK;
}

void ronda_audio_apply_volume(uint8_t volume)
{
    if (volume > 100) {
        volume = 100;
    }
    if (!s_speaker_ready || !s_speaker) {
        return;
    }
    int ret = esp_codec_dev_set_out_vol(s_speaker, (int)volume);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "Set ES8311 speaker volume %u%% failed (%d)", volume, ret);
    }
}

void ronda_haptic_pulse(uint32_t duration_ms, uint8_t strength_pct)
{
    if (strength_pct > 100) {
        strength_pct = 100;
    }
    if (duration_ms < 10) {
        duration_ms = 10;
    }
    if (bsp_motor_set_strength(strength_pct) == ESP_OK && s_haptic_timer) {
        xTimerChangePeriod(s_haptic_timer, pdMS_TO_TICKS(duration_ms), 0);
        xTimerStart(s_haptic_timer, 0);
    }
}

void ronda_state_get(ronda_state_t *out)
{
    if (!out) {
        return;
    }
    lock_state();
    *out = s_state;
    unlock_state();
}

void ronda_state_set_screen(ronda_screen_t screen)
{
    lock_state();
    s_state.active_screen = screen;
    unlock_state();
}

ronda_screen_t ronda_state_get_screen(void)
{
    lock_state();
    ronda_screen_t screen = s_state.active_screen;
    unlock_state();
    return screen;
}

void ronda_state_set_wifi(bool configured, bool connecting, bool connected,
                          const char *ssid, const char *ip, int8_t rssi)
{
    lock_state();
    s_state.wifi_configured = configured;
    s_state.wifi_connecting = connecting;
    s_state.wifi_connected = connected;
    s_state.wifi_rssi = rssi;
    if (ssid && ssid[0] != '\0') {
        strlcpy(s_state.wifi_ssid, ssid, sizeof(s_state.wifi_ssid));
    }
    if (ip && ip[0] != '\0') {
        strlcpy(s_state.wifi_ip, ip, sizeof(s_state.wifi_ip));
    }
    if (!connected) {
        s_state.server_reachable = false;
    }
    unlock_state();
}

void ronda_state_set_server_reachable(bool reachable)
{
    lock_state();
    s_state.server_reachable = reachable;
    unlock_state();
}

uint8_t ronda_state_set_volume(int new_volume)
{
    if (new_volume < 0) {
        new_volume = 0;
    }
    if (new_volume > 100) {
        new_volume = 100;
    }
    uint8_t vol = (uint8_t)new_volume;
    uint8_t lang = 0;

    lock_state();
    s_state.volume = vol;
    lang = s_state.lang_idx;
    unlock_state();

    ronda_audio_apply_volume(vol);
    nvs_save_app_settings(vol, lang);
    return vol;
}

uint8_t ronda_state_set_language(uint8_t lang_idx)
{
    if (lang_idx >= RONDA_LANG_COUNT) {
        lang_idx = 0;
    }
    uint8_t vol = 70;

    lock_state();
    s_state.lang_idx = lang_idx;
    vol = s_state.volume;
    unlock_state();

    nvs_save_app_settings(vol, lang_idx);
    return lang_idx;
}

bool ronda_state_set_language_by_code(const char *code)
{
    if (!code || code[0] == '\0') {
        return false;
    }
    for (uint8_t i = 0; i < RONDA_LANG_COUNT; ++i) {
        if (strcasecmp(code, RONDA_LANG_META[i].code) == 0 ||
            strcasecmp(code, RONDA_LANG_META[i].name) == 0) {
            ronda_state_set_language(i);
            return true;
        }
    }
    return false;
}

void ronda_state_set_ai_online(bool online)
{
    lock_state();
    s_state.ai_online = online;
    unlock_state();
}

void ronda_state_set_banner(const char *banner, const char *subtext)
{
    lock_state();
    if (banner && banner[0] != '\0') {
        strlcpy(s_state.banner, banner, sizeof(s_state.banner));
    }
    if (subtext) {
        strlcpy(s_state.subtext, subtext, sizeof(s_state.subtext));
    }
    unlock_state();
}

void ronda_state_set_camera(bool ready, const char *status)
{
    lock_state();
    s_state.camera_ready = ready;
    if (status) {
        strlcpy(s_state.camera_status, status, sizeof(s_state.camera_status));
    }
    unlock_state();
}

void ronda_state_set_scan_progress(bool in_progress, const char *status)
{
    lock_state();
    s_state.scan_in_progress = in_progress;
    if (status) {
        strlcpy(s_state.camera_status, status, sizeof(s_state.camera_status));
    }
    if (in_progress) {
        s_state.scan_result_visible = true;
        strlcpy(s_state.scan_banner, "Scanning Malaysian Law...", sizeof(s_state.scan_banner));
        strlcpy(s_state.scan_bylaw, "Analyzing evidence via RondaAI Vision", sizeof(s_state.scan_bylaw));
        strlcpy(s_state.scan_severity, "SCANNING", sizeof(s_state.scan_severity));
    }
    unlock_state();
}

void ronda_state_set_scan_result(const char *banner, const char *bylaw, const char *severity)
{
    lock_state();
    s_state.scan_in_progress = false;
    s_state.scan_result_visible = true;
    strlcpy(s_state.scan_banner, (banner && banner[0]) ? banner : "Evidence scanned", sizeof(s_state.scan_banner));
    strlcpy(s_state.scan_bylaw, bylaw ? bylaw : "", sizeof(s_state.scan_bylaw));
    strlcpy(s_state.scan_severity, (severity && severity[0]) ? severity : "INFO", sizeof(s_state.scan_severity));

    /* Mirror finding to Main Menu status card as well */
    strlcpy(s_state.banner, s_state.scan_banner, sizeof(s_state.banner));
    if (s_state.scan_bylaw[0] != '\0') {
        strlcpy(s_state.subtext, s_state.scan_bylaw, sizeof(s_state.subtext));
    }
    unlock_state();
}

void ronda_state_clear_scan_result(void)
{
    lock_state();
    s_state.scan_result_visible = false;
    unlock_state();
}

ronda_chk_status_t ronda_state_cycle_checklist(int index)
{
    if (index < 0 || index >= RONDA_CHECKLIST_COUNT) {
        return RONDA_CHK_OPEN;
    }
    lock_state();
    ronda_chk_status_t cur = s_state.checklist[index];
    ronda_chk_status_t next = (cur == RONDA_CHK_OPEN) ? RONDA_CHK_PASS :
                              (cur == RONDA_CHK_PASS) ? RONDA_CHK_VIOLATION : RONDA_CHK_OPEN;
    s_state.checklist[index] = next;
    unlock_state();
    return next;
}

bool ronda_state_set_checklist_by_id(const char *item_id, ronda_chk_status_t status)
{
    if (!item_id) {
        return false;
    }
    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        if (strcasecmp(RONDA_CHECKLIST_META[i].id, item_id) == 0) {
            lock_state();
            s_state.checklist[i] = status;
            unlock_state();
            return true;
        }
    }
    return false;
}

const char *ronda_chk_status_str(ronda_chk_status_t status)
{
    switch (status) {
    case RONDA_CHK_PASS:
        return "PASS";
    case RONDA_CHK_VIOLATION:
        return "VIOLATION";
    case RONDA_CHK_OPEN:
    default:
        return "OPEN";
    }
}

ronda_chk_status_t ronda_chk_status_from_str(const char *str)
{
    if (!str) {
        return RONDA_CHK_OPEN;
    }
    if (strcasecmp(str, "PASS") == 0 || strcasecmp(str, "OK") == 0 ||
        strcasecmp(str, "COMPLIANT") == 0 || strcasecmp(str, "LOCKED") == 0 ||
        strcasecmp(str, "CHECKED") == 0) {
        return RONDA_CHK_PASS;
    }
    if (strcasecmp(str, "VIOLATION") == 0 || strcasecmp(str, "FAIL") == 0 ||
        strcasecmp(str, "ISSUE") == 0 || strcasecmp(str, "CRITICAL") == 0) {
        return RONDA_CHK_VIOLATION;
    }
    return RONDA_CHK_OPEN;
}
