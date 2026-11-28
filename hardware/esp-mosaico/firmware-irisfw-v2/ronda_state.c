// SPDX-License-Identifier: Apache-2.0
#include "ronda_state.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "bsp/esp_mosaico.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include "mbedtls/platform_util.h"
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
static char s_custom_pass[65];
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

static bool normalize_server_url(const char *raw, char *out, size_t out_size)
{
    if (!raw || !out || out_size < 16) {
        return false;
    }

    while (*raw && isspace((unsigned char)*raw)) {
        ++raw;
    }
    size_t len = strlen(raw);
    while (len > 0 && isspace((unsigned char)raw[len - 1])) {
        --len;
    }
    if (len == 0) {
        return false;
    }

    char tmp[128];
    if (len >= sizeof(tmp)) {
        len = sizeof(tmp) - 1;
    }
    memcpy(tmp, raw, len);
    tmp[len] = '\0';

    if (strncasecmp(tmp, "http://", 7) != 0 && strncasecmp(tmp, "https://", 8) != 0) {
        bool local_hint = isdigit((unsigned char)tmp[0]) ||
                          strncasecmp(tmp, "localhost", 9) == 0;
        strlcpy(out, local_hint ? "http://" : "https://", out_size);
        strlcat(out, tmp, out_size);
    } else {
        strlcpy(out, tmp, out_size);
    }

    /* Strip trailing slashes */
    size_t out_len = strlen(out);
    while (out_len > 8 && out[out_len - 1] == '/') {
        out[--out_len] = '\0';
    }

    /* Strip accidentally pasted /api/device suffix */
    const size_t suffix_len = strlen("/api/device");
    if (out_len > suffix_len + 8 &&
        strcasecmp(out + out_len - suffix_len, "/api/device") == 0) {
        out[out_len - suffix_len] = '\0';
    }

    return out[0] != '\0';
}

static void nvs_load_app_settings(void)
{
    nvs_handle_t handle;
    if (nvs_open(RONDA_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t v = s_state.volume;
    uint8_t l = s_state.lang_idx;
    if (nvs_get_u8(handle, "volume", &v) == ESP_OK && v <= 100) {
        s_state.volume = v;
    }
    if (nvs_get_u8(handle, "lang_idx", &l) == ESP_OK && l < RONDA_LANG_COUNT) {
        s_state.lang_idx = l;
    }

    size_t ssid_len = sizeof(s_state.custom_ssid);
    if (nvs_get_str(handle, "custom_ssid", s_state.custom_ssid, &ssid_len) != ESP_OK) {
        s_state.custom_ssid[0] = '\0';
    }

    size_t pass_len = sizeof(s_custom_pass);
    if (nvs_get_str(handle, "custom_pass", s_custom_pass, &pass_len) != ESP_OK) {
        s_custom_pass[0] = '\0';
    }

    char saved_url[128] = {0};
    size_t url_len = sizeof(saved_url);
    if (nvs_get_str(handle, "server_url", saved_url, &url_len) == ESP_OK) {
        char norm[128];
        if (normalize_server_url(saved_url, norm, sizeof(norm))) {
            strlcpy(s_state.server_url, norm, sizeof(s_state.server_url));
        }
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
    memset(s_custom_pass, 0, sizeof(s_custom_pass));
    s_state.active_screen = RONDA_SCREEN_MAIN;
    s_state.volume = 70;
    s_state.lang_idx = 0; /* EN */
    strlcpy(s_state.wifi_ip, "Not Connected", sizeof(s_state.wifi_ip));
    strlcpy(s_state.wifi_ssid, "Unconfigured", sizeof(s_state.wifi_ssid));
    strlcpy(s_state.server_url, RONDA_SERVER_BASE_URL, sizeof(s_state.server_url));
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

    nvs_load_app_settings();

    (void)bsp_motor_init();
    s_haptic_timer = xTimerCreate("haptic_off", pdMS_TO_TICKS(30), pdFALSE, NULL, haptic_timer_cb);

    ESP_LOGI(TAG, "State initialized: MAC=%s vol=%u%% lang=%s custom_wifi=%s url=%s",
             s_state.mac_str, s_state.volume, RONDA_LANG_META[s_state.lang_idx].code,
             s_state.custom_ssid[0] ? s_state.custom_ssid : "(none)",
             s_state.server_url);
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

void ronda_state_get_server_url(char *out, size_t out_size)
{
    if (!out || out_size == 0) {
        return;
    }
    lock_state();
    const char *src = (s_state.server_url[0] != '\0') ? s_state.server_url : RONDA_SERVER_BASE_URL;
    strlcpy(out, src, out_size);
    unlock_state();
}

bool ronda_state_get_custom_wifi(char *ssid_out, size_t ssid_size,
                                 char *pass_out, size_t pass_size)
{
    bool has_ssid = false;
    lock_state();
    has_ssid = (s_state.custom_ssid[0] != '\0');
    if (ssid_out && ssid_size > 0) {
        strlcpy(ssid_out, s_state.custom_ssid, ssid_size);
    }
    if (pass_out && pass_size > 0) {
        strlcpy(pass_out, s_custom_pass, pass_size);
    }
    unlock_state();
    return has_ssid;
}

esp_err_t ronda_state_set_wifi_and_url(const char *ssid, const char *pass, const char *server_url)
{
    bool update_wifi = (ssid && ssid[0] != '\0');
    char norm_url[128] = {0};
    bool update_url = normalize_server_url(server_url, norm_url, sizeof(norm_url));

    char ssid_copy[33] = {0};
    char pass_copy[65] = {0};
    char url_copy[128] = {0};

    lock_state();
    if (update_wifi) {
        strlcpy(s_state.custom_ssid, ssid, sizeof(s_state.custom_ssid));
        strlcpy(s_custom_pass, pass ? pass : "", sizeof(s_custom_pass));
    }
    if (update_url) {
        strlcpy(s_state.server_url, norm_url, sizeof(s_state.server_url));
    }
    strlcpy(ssid_copy, s_state.custom_ssid, sizeof(ssid_copy));
    strlcpy(pass_copy, s_custom_pass, sizeof(pass_copy));
    strlcpy(url_copy, s_state.server_url, sizeof(url_copy));
    unlock_state();

    nvs_handle_t handle;
    esp_err_t err = nvs_open(RONDA_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        if (update_wifi) {
            (void)nvs_set_str(handle, "custom_ssid", ssid_copy);
            (void)nvs_set_str(handle, "custom_pass", pass_copy);
        }
        if (update_url) {
            (void)nvs_set_str(handle, "server_url", url_copy);
        }
        err = nvs_commit(handle);
        nvs_close(handle);
    }

    mbedtls_platform_zeroize(pass_copy, sizeof(pass_copy));
    ESP_LOGI(TAG, "Saved config in NVS (%s): wifi=%s url=%s",
             esp_err_to_name(err),
             ssid_copy[0] ? ssid_copy : "(unchanged)",
             url_copy);
    return err;
}

void ronda_state_set_ap_mode(bool active)
{
    lock_state();
    s_state.ap_mode_active = active;
    unlock_state();
}

bool ronda_state_is_ap_mode(void)
{
    lock_state();
    bool active = s_state.ap_mode_active;
    unlock_state();
    return active;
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
