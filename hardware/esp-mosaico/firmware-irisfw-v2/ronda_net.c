// SPDX-License-Identifier: Apache-2.0
#include "ronda_net.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "app_config.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include "ronda_ui.h"

static const char *TAG = "ronda_net";

#define DEVICE_ENDPOINT_URL       RONDA_SERVER_BASE_URL "/api/device"
#define PREVIEW_ENDPOINT_URL      RONDA_SERVER_BASE_URL "/api/device?preview=1"
#define HTTP_RESP_BUF_SIZE        4096
#define MAX_UPLOAD_JPEG_SIZE      (160 * 1024)
#define POLL_INTERVAL_MS          3500
#define WIFI_RETRY_MIN_MS         2000
#define WIFI_RETRY_MAX_MS         10000

typedef enum {
    NET_CMD_SYNC_DEVICE = 0,
    NET_CMD_POLL_STATUS,
    NET_CMD_AI_TOGGLE,
    NET_CMD_EXPLAIN_OWNER,
    NET_CMD_TOGGLE_CHECKLIST,
    NET_CMD_SNAP_JPEG,
    NET_CMD_PREVIEW_JPEG,
    NET_CMD_WIFI_RECONNECT,
} net_cmd_type_t;

typedef struct {
    net_cmd_type_t type;
    bool flag;
    int index;
    ronda_chk_status_t status;
} net_cmd_t;

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
} http_resp_acc_t;

static QueueHandle_t s_cmd_queue;
static SemaphoreHandle_t s_jpeg_lock;
static uint8_t *s_preview_buf;
static size_t s_preview_len;
static volatile bool s_preview_busy;
static uint8_t *s_snap_buf;
static size_t s_snap_len;
static char *s_http_resp_buf;

static bool s_wifi_started;
static bool s_wifi_has_creds;
static char s_current_ssid[33];
static uint32_t s_reconnect_delay_ms = WIFI_RETRY_MIN_MS;
static TickType_t s_next_reconnect_tick;
static volatile bool s_want_reconnect;

/* ---------- Minimal, safe, zero-dependency JSON helpers ---------- */

static void json_escape(const char *src, char *dst, size_t dst_size)
{
    if (!dst || dst_size == 0) {
        return;
    }
    size_t j = 0;
    if (src) {
        for (size_t i = 0; src[i] != '\0' && j + 2 < dst_size; ++i) {
            unsigned char c = (unsigned char)src[i];
            if (c == '"' || c == '\\') {
                dst[j++] = '\\';
                dst[j++] = (char)c;
            } else if (c >= 0x20 && c < 0x7f) {
                dst[j++] = (char)c;
            }
        }
    }
    dst[j] = '\0';
}

static const char *json_find_key_value(const char *json, const char *key)
{
    if (!json || !key || !key[0]) {
        return NULL;
    }
    char pattern[64];
    int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    if (n <= 0 || (size_t)n >= sizeof(pattern)) {
        return NULL;
    }
    const char *p = json;
    while ((p = strstr(p, pattern)) != NULL) {
        p += (size_t)n;
        while (*p && isspace((unsigned char)*p)) {
            ++p;
        }
        if (*p == ':') {
            ++p;
            while (*p && isspace((unsigned char)*p)) {
                ++p;
            }
            return p;
        }
    }
    return NULL;
}

static bool json_extract_string(const char *json, const char *key, char *out, size_t out_size)
{
    if (!out || out_size == 0) {
        return false;
    }
    const char *p = json_find_key_value(json, key);
    if (!p || *p != '"') {
        return false;
    }
    ++p;
    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_size) {
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            if (*p == 'n') {
                out[j++] = ' ';
            } else if (*p == 't') {
                out[j++] = ' ';
            } else {
                out[j++] = *p;
            }
            ++p;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return true;
}

static bool json_extract_bool(const char *json, const char *key, bool *out)
{
    const char *p = json_find_key_value(json, key);
    if (!p || !out) {
        return false;
    }
    if (strncmp(p, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool json_extract_int(const char *json, const char *key, int *out)
{
    const char *p = json_find_key_value(json, key);
    if (!p || !out) {
        return false;
    }
    if (*p != '-' && !isdigit((unsigned char)*p)) {
        return false;
    }
    *out = (int)strtol(p, NULL, 10);
    return true;
}

/* Parse checklist item whether value is "PASS", true/false, or {"status":"PASS"} */
static void parse_checklist_item(const char *json, const char *item_id)
{
    const char *val = json_find_key_value(json, item_id);
    if (!val) {
        return;
    }
    if (*val == '"') {
        char buf[24];
        if (json_extract_string(json, item_id, buf, sizeof(buf))) {
            ronda_state_set_checklist_by_id(item_id, ronda_chk_status_from_str(buf));
        }
    } else if (strncmp(val, "true", 4) == 0) {
        ronda_state_set_checklist_by_id(item_id, RONDA_CHK_PASS);
    } else if (*val == '{') {
        /* Look for "status":"..." within next 160 chars */
        char slice[160];
        strlcpy(slice, val, sizeof(slice));
        char *close_brace = strchr(slice, '}');
        if (close_brace) {
            close_brace[1] = '\0';
        }
        char st[24];
        if (json_extract_string(slice, "status", st, sizeof(st))) {
            ronda_state_set_checklist_by_id(item_id, ronda_chk_status_from_str(st));
        }
    }
}

/* Also handle checklist array form: [{"id":"licence_premise","status":"PASS"}, ...] */
static void parse_checklist_array(const char *json)
{
    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        const char *id = RONDA_CHECKLIST_META[i].id;
        parse_checklist_item(json, id);

        char needle[64];
        snprintf(needle, sizeof(needle), "\"%s\"", id);
        const char *pos = strstr(json, needle);
        if (pos) {
            /* Check if "status" appears shortly after this id inside an object */
            char window[180];
            strlcpy(window, pos, sizeof(window));
            char *brace = strchr(window, '}');
            if (brace) {
                brace[1] = '\0';
            }
            char st[24];
            if (json_extract_string(window, "status", st, sizeof(st))) {
                ronda_state_set_checklist_by_id(id, ronda_chk_status_from_str(st));
            }
        }
    }

    /* Backward compatibility with legacy v1 boolean checklist keys */
    bool legacy = false;
    if (json_extract_bool(json, "licence", &legacy) && legacy) {
        ronda_state_set_checklist_by_id("licence_premise", RONDA_CHK_PASS);
    }
    if (json_extract_bool(json, "signboard", &legacy) && legacy) {
        ronda_state_set_checklist_by_id("signboard_ads", RONDA_CHK_PASS);
    }
    if (json_extract_bool(json, "hygiene", &legacy) && legacy) {
        ronda_state_set_checklist_by_id("food_hygiene", RONDA_CHK_PASS);
    }
}

static void apply_device_poll_json(const char *json)
{
    if (!json || json[0] == '\0') {
        return;
    }

    bool ai_flag = false;
    if (json_extract_bool(json, "ai_online", &ai_flag)) {
        ronda_state_set_ai_online(ai_flag);
    } else if (json_extract_bool(json, "agora_active", &ai_flag)) {
        ronda_state_set_ai_online(ai_flag);
    } else if (json_extract_bool(json, "supervisor_live", &ai_flag)) {
        ronda_state_set_ai_online(ai_flag);
    }

    char banner[160] = {0};
    char subtext[160] = {0};
    bool has_banner = json_extract_string(json, "banner", banner, sizeof(banner));
    bool has_subtext = json_extract_string(json, "subtext", subtext, sizeof(subtext));
    if (has_banner || has_subtext) {
        ronda_state_set_banner(has_banner ? banner : NULL, has_subtext ? subtext : NULL);
    }

    char lang_code[16] = {0};
    if (json_extract_string(json, "language", lang_code, sizeof(lang_code))) {
        (void)ronda_state_set_language_by_code(lang_code);
    }

    int remote_vol = -1;
    if (json_extract_int(json, "volume", &remote_vol) && remote_vol >= 0 && remote_vol <= 100) {
        ronda_state_t cur;
        ronda_state_get(&cur);
        if (cur.volume != (uint8_t)remote_vol) {
            (void)ronda_state_set_volume(remote_vol);
        }
    }

    parse_checklist_array(json);
    ronda_ui_request_refresh();
}

/* ---------- HTTP Client Core ---------- */

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data && evt->data && evt->data_len > 0) {
        http_resp_acc_t *acc = (http_resp_acc_t *)evt->user_data;
        size_t avail = (acc->cap > 1 && acc->len < acc->cap - 1) ? (acc->cap - 1 - acc->len) : 0;
        size_t to_copy = (size_t)evt->data_len < avail ? (size_t)evt->data_len : avail;
        if (to_copy > 0) {
            memcpy(acc->buf + acc->len, evt->data, to_copy);
            acc->len += to_copy;
            acc->buf[acc->len] = '\0';
        }
    }
    return ESP_OK;
}

static esp_err_t http_request(esp_http_client_method_t method,
                              const char *url,
                              const char *content_type,
                              const void *post_data,
                              size_t post_len,
                              int timeout_ms,
                              int *out_status,
                              char *resp_buf,
                              size_t resp_cap)
{
    http_resp_acc_t acc = {
        .buf = resp_buf,
        .cap = resp_cap,
        .len = 0,
    };
    if (resp_buf && resp_cap > 0) {
        resp_buf[0] = '\0';
    }

    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = timeout_ms,
        .event_handler = http_event_handler,
        .user_data = &acc,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        return ESP_ERR_NO_MEM;
    }

    if (content_type) {
        esp_http_client_set_header(client, "Content-Type", content_type);
    }
    if (method == HTTP_METHOD_POST && post_data && post_len > 0) {
        esp_http_client_set_post_field(client, (const char *)post_data, (int)post_len);
    }

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK && out_status) {
        *out_status = esp_http_client_get_status_code(client);
    }
    esp_http_client_cleanup(client);
    return err;
}

/* ---------- Wi-Fi Lifecycle & Credentials ---------- */

static bool configure_wifi_credentials(void)
{
    app_config_wifi_t shared_wifi;
    esp_err_t err = app_config_load_wifi(&shared_wifi);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Loaded Wi-Fi credentials from Vibe Mode shared config");
        wifi_config_t wifi_cfg = {0};
        strlcpy((char *)wifi_cfg.sta.ssid, shared_wifi.ssid, sizeof(wifi_cfg.sta.ssid));
        strlcpy((char *)wifi_cfg.sta.password, shared_wifi.password, sizeof(wifi_cfg.sta.password));
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
        wifi_cfg.sta.pmf_cfg.capable = true;
        wifi_cfg.sta.pmf_cfg.required = false;

        strlcpy(s_current_ssid, shared_wifi.ssid, sizeof(s_current_ssid));
        mbedtls_platform_zeroize(&shared_wifi, sizeof(shared_wifi));

        (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
        err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
        mbedtls_platform_zeroize(&wifi_cfg, sizeof(wifi_cfg));
        if (err == ESP_OK) {
            s_wifi_has_creds = true;
            ronda_state_set_wifi(true, true, false, s_current_ssid, "Connecting...", 0);
            return true;
        }
    }
    mbedtls_platform_zeroize(&shared_wifi, sizeof(shared_wifi));

    /* Fallback: check if esp_wifi already has saved STA credentials in flash NVS */
    (void)esp_wifi_set_storage(WIFI_STORAGE_FLASH);
    wifi_config_t flash_cfg = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &flash_cfg) == ESP_OK && flash_cfg.sta.ssid[0] != '\0') {
        strlcpy(s_current_ssid, (const char *)flash_cfg.sta.ssid, sizeof(s_current_ssid));
        mbedtls_platform_zeroize(&flash_cfg, sizeof(flash_cfg));
        ESP_LOGI(TAG, "Using fallback saved Wi-Fi STA credentials");
        s_wifi_has_creds = true;
        ronda_state_set_wifi(true, true, false, s_current_ssid, "Connecting...", 0);
        return true;
    }
    mbedtls_platform_zeroize(&flash_cfg, sizeof(flash_cfg));

    s_wifi_has_creds = false;
    strlcpy(s_current_ssid, "Set in Vibe Mode", sizeof(s_current_ssid));
    ronda_state_set_wifi(false, false, false, s_current_ssid, "No Wi-Fi Creds", 0);
    ESP_LOGW(TAG, "Wi-Fi credentials unconfigured; configure in Vibe Mode");
    return false;
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            if (s_wifi_has_creds) {
                (void)esp_wifi_connect();
            }
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            ESP_LOGW(TAG, "Wi-Fi disconnected; scheduling reconnect in %" PRIu32 " ms", s_reconnect_delay_ms);
            ronda_state_set_wifi(s_wifi_has_creds, s_wifi_has_creds, false,
                                 s_current_ssid, "Reconnecting...", 0);
            ronda_ui_request_refresh();
            if (s_wifi_has_creds) {
                s_next_reconnect_tick = xTaskGetTickCount() + pdMS_TO_TICKS(s_reconnect_delay_ms);
                s_want_reconnect = true;
                if (s_reconnect_delay_ms < WIFI_RETRY_MAX_MS) {
                    s_reconnect_delay_ms = (s_reconnect_delay_ms * 3U) / 2U;
                    if (s_reconnect_delay_ms > WIFI_RETRY_MAX_MS) {
                        s_reconnect_delay_ms = WIFI_RETRY_MAX_MS;
                    }
                }
            }
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *evt = (const ip_event_got_ip_t *)event_data;
        char ip_str[20];
        snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&evt->ip_info.ip));

        wifi_ap_record_t ap_info = {0};
        int8_t rssi = 0;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            rssi = ap_info.rssi;
            if (ap_info.ssid[0] != '\0') {
                strlcpy(s_current_ssid, (const char *)ap_info.ssid, sizeof(s_current_ssid));
            }
        }

        s_reconnect_delay_ms = WIFI_RETRY_MIN_MS;
        s_want_reconnect = false;
        ronda_state_set_wifi(true, false, true, s_current_ssid, ip_str, rssi);
        ESP_LOGI(TAG, "Wi-Fi connected! IP=%s RSSI=%d", ip_str, rssi);
        ronda_ui_request_refresh();

        /* Immediately sync device profile + fetch latest dashboard status */
        ronda_net_request_sync_device();
        ronda_net_request_poll();
    }
}

/* ---------- HTTP Action Handlers ---------- */

static void exec_sync_device(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected) {
        return;
    }

    char esc_ssid[72], esc_ip[40], esc_mac[40];
    json_escape(st.wifi_ssid, esc_ssid, sizeof(esc_ssid));
    json_escape(st.wifi_ip, esc_ip, sizeof(esc_ip));
    json_escape(st.mac_str, esc_mac, sizeof(esc_mac));

    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];
    char payload[384];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"device_sync\",\"ip\":\"%s\",\"ssid\":\"%s\","
                       "\"mac\":\"%s\",\"volume\":%u,\"language\":\"%s\","
                       "\"language_name\":\"%s\",\"firmware\":\"%s\",\"channel\":\"%s\"}",
                       esc_ip, esc_ssid, esc_mac, (unsigned)st.volume,
                       lang->code, lang->name, RONDA_FIRMWARE_ID, RONDA_AGORA_CHANNEL);
    if (len <= 0 || (size_t)len >= sizeof(payload)) {
        return;
    }

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, DEVICE_ENDPOINT_URL, "application/json",
                                 payload, (size_t)len, 4000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        ESP_LOGI(TAG, "Device sync OK (%d)", status);
    } else {
        ronda_state_set_server_reachable(false);
        ESP_LOGW(TAG, "Device sync failed: err=%s http=%d", esp_err_to_name(err), status);
    }
    ronda_ui_request_refresh();
}

static void exec_poll_status(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected) {
        return;
    }

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_GET, DEVICE_ENDPOINT_URL, NULL,
                                 NULL, 0, 3500, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        apply_device_poll_json(s_http_resp_buf);
    } else {
        ronda_state_set_server_reachable(false);
        ronda_ui_request_refresh();
    }
}

static void exec_ai_toggle(bool enabled)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected) {
        ronda_state_set_banner("Wi-Fi Offline", "Connect Wi-Fi to start Agora AI");
        ronda_ui_request_refresh();
        return;
    }

    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];
    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"ai_toggle\",\"enabled\":%s,\"language\":\"%s\",\"channel\":\"%s\"}",
                       enabled ? "true" : "false", lang->code, RONDA_AGORA_CHANNEL);

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, DEVICE_ENDPOINT_URL, "application/json",
                                 payload, (size_t)len, 6000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        ronda_state_set_ai_online(enabled);
        apply_device_poll_json(s_http_resp_buf);
        ESP_LOGI(TAG, "Agora AI toggled -> %s (HTTP %d)", enabled ? "ON" : "OFF", status);
    } else {
        ronda_state_set_server_reachable(false);
        ronda_state_set_banner("Agora Sync Failed", "Check RondaAI server on 172.24.30.167:3000");
        ronda_ui_request_refresh();
    }
}

static void exec_explain_owner(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];

    if (!st.wifi_connected) {
        ronda_state_set_banner("Wi-Fi Offline", "Reconnect Wi-Fi for Owner Readout");
        ronda_ui_request_refresh();
        return;
    }

    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"explain_owner\",\"language\":\"%s\",\"language_name\":\"%s\"}",
                       lang->code, lang->name);

    char msg[128];
    snprintf(msg, sizeof(msg), "Reading violations in %s...", lang->name);
    ronda_state_set_banner("Owner Readout Requested", msg);
    ronda_ui_request_refresh();

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, DEVICE_ENDPOINT_URL, "application/json",
                                 payload, (size_t)len, 8000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        char resp_banner[160] = {0};
        char resp_sub[160] = {0};
        bool got_b = json_extract_string(s_http_resp_buf, "banner", resp_banner, sizeof(resp_banner));
        bool got_s = json_extract_string(s_http_resp_buf, "subtext", resp_sub, sizeof(resp_sub));
        if (!got_s) {
            got_s = json_extract_string(s_http_resp_buf, "message", resp_sub, sizeof(resp_sub));
        }
        if (got_b || got_s) {
            ronda_state_set_banner(got_b ? resp_banner : "Owner Readout Sent",
                                   got_s ? resp_sub : msg);
        } else {
            snprintf(msg, sizeof(msg), "Audio readout active (%s)", lang->display);
            ronda_state_set_banner("Owner Readout Sent", msg);
        }
        ronda_haptic_pulse(35, 70);
    } else {
        ronda_state_set_server_reachable(false);
        ronda_state_set_banner("Readout Failed", "Server unreachable on 172.24.30.167:3000");
    }
    ronda_ui_request_refresh();
}

static void exec_toggle_checklist(int idx, ronda_chk_status_t st_val)
{
    if (idx < 0 || idx >= RONDA_CHECKLIST_COUNT) {
        return;
    }
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected) {
        return;
    }

    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"toggle_checklist\",\"itemId\":\"%s\",\"status\":\"%s\"}",
                       RONDA_CHECKLIST_META[idx].id, ronda_chk_status_str(st_val));

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, DEVICE_ENDPOINT_URL, "application/json",
                                 payload, (size_t)len, 4000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        ESP_LOGI(TAG, "Checklist synced: %s=%s", RONDA_CHECKLIST_META[idx].id, ronda_chk_status_str(st_val));
    } else {
        ronda_state_set_server_reachable(false);
    }
    ronda_ui_request_refresh();
}

static void exec_upload_preview(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected || st.scan_in_progress) {
        s_preview_busy = false;
        return;
    }

    size_t len = 0;
    xSemaphoreTake(s_jpeg_lock, portMAX_DELAY);
    len = s_preview_len;
    xSemaphoreGive(s_jpeg_lock);

    if (len == 0 || !s_preview_buf) {
        s_preview_busy = false;
        return;
    }

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, PREVIEW_ENDPOINT_URL, "image/jpeg",
                                 s_preview_buf, len, 2500, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
    }
    s_preview_busy = false;
}

static void exec_snap_and_scan(void)
{
    ronda_state_t st;
    ronda_state_get(&st);

    size_t len = 0;
    xSemaphoreTake(s_jpeg_lock, portMAX_DELAY);
    len = s_snap_len;
    xSemaphoreGive(s_jpeg_lock);

    if (!st.wifi_connected) {
        ronda_state_set_scan_result("Wi-Fi Offline", "Connect Wi-Fi to run Malaysian Law Vision AI", "OFFLINE");
        ronda_state_set_camera(st.camera_ready, st.camera_ready ? "LIVE" : "Plug Camera into Left H2");
        ronda_ui_request_refresh();
        return;
    }
    if (len == 0 || !s_snap_buf) {
        ronda_state_set_scan_result("Capture Error", "No JPEG frame available", "ERROR");
        ronda_ui_request_refresh();
        return;
    }

    ESP_LOGI(TAG, "Uploading SNAP & SCAN JPEG (%u bytes) to %s", (unsigned)len, DEVICE_ENDPOINT_URL);
    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, DEVICE_ENDPOINT_URL, "image/jpeg",
                                 s_snap_buf, len, 15000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);

    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);

        char banner[160] = {0};
        char bylaw[120] = {0};
        char severity[32] = {0};
        char subtext[160] = {0};

        if (!json_extract_string(s_http_resp_buf, "banner", banner, sizeof(banner))) {
            if (!json_extract_string(s_http_resp_buf, "finding", banner, sizeof(banner))) {
                strlcpy(banner, "Evidence Logged & Analyzed", sizeof(banner));
            }
        }
        if (!json_extract_string(s_http_resp_buf, "bylaw", bylaw, sizeof(bylaw))) {
            if (!json_extract_string(s_http_resp_buf, "subtext", bylaw, sizeof(bylaw))) {
                (void)json_extract_string(s_http_resp_buf, "clause", bylaw, sizeof(bylaw));
            }
        }
        if (!json_extract_string(s_http_resp_buf, "severity", severity, sizeof(severity))) {
            if (!json_extract_string(s_http_resp_buf, "hud_state", severity, sizeof(severity))) {
                strlcpy(severity, "VERIFIED", sizeof(severity));
            }
        }
        (void)json_extract_string(s_http_resp_buf, "subtext", subtext, sizeof(subtext));

        ronda_state_set_scan_result(banner, bylaw[0] ? bylaw : subtext, severity);
        parse_checklist_array(s_http_resp_buf);
        ronda_haptic_pulse(60, 85);
        ESP_LOGI(TAG, "Vision AI result: [%s] %s | %s", severity, banner, bylaw);
    } else {
        ronda_state_set_server_reachable(false);
        char err_detail[96];
        snprintf(err_detail, sizeof(err_detail), "HTTP %d (%s) - check 172.24.30.167:3000",
                 status, esp_err_to_name(err));
        ronda_state_set_scan_result("Scan Upload Failed", err_detail, "ERROR");
        ESP_LOGW(TAG, "SNAP & SCAN upload failed: %s", err_detail);
    }

    ronda_state_t post_st;
    ronda_state_get(&post_st);
    ronda_state_set_camera(post_st.camera_ready, post_st.camera_ready ? "LIVE" : "Plug Camera into Left H2");
    ronda_ui_request_refresh();
}

static void exec_wifi_reconnect(void)
{
    ESP_LOGI(TAG, "Manual Wi-Fi reconnect requested");
    s_reconnect_delay_ms = WIFI_RETRY_MIN_MS;
    s_want_reconnect = false;
    (void)esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));
    if (configure_wifi_credentials()) {
        (void)esp_wifi_connect();
    }
    ronda_ui_request_refresh();
}

static void ronda_net_task(void *arg)
{
    (void)arg;
    TickType_t last_poll_tick = xTaskGetTickCount();

    while (true) {
        if (s_want_reconnect && (int32_t)(xTaskGetTickCount() - s_next_reconnect_tick) >= 0) {
            s_want_reconnect = false;
            if (s_wifi_has_creds) {
                (void)esp_wifi_connect();
            }
        }

        net_cmd_t cmd;
        if (xQueueReceive(s_cmd_queue, &cmd, pdMS_TO_TICKS(250)) == pdTRUE) {
            switch (cmd.type) {
            case NET_CMD_SYNC_DEVICE:
                exec_sync_device();
                break;
            case NET_CMD_POLL_STATUS:
                exec_poll_status();
                last_poll_tick = xTaskGetTickCount();
                break;
            case NET_CMD_AI_TOGGLE:
                exec_ai_toggle(cmd.flag);
                break;
            case NET_CMD_EXPLAIN_OWNER:
                exec_explain_owner();
                break;
            case NET_CMD_TOGGLE_CHECKLIST:
                exec_toggle_checklist(cmd.index, cmd.status);
                break;
            case NET_CMD_SNAP_JPEG:
                exec_snap_and_scan();
                last_poll_tick = xTaskGetTickCount();
                break;
            case NET_CMD_PREVIEW_JPEG:
                exec_upload_preview();
                break;
            case NET_CMD_WIFI_RECONNECT:
                exec_wifi_reconnect();
                break;
            default:
                break;
            }
        }

        /* Periodic poll when connected and not scanning */
        if ((xTaskGetTickCount() - last_poll_tick) >= pdMS_TO_TICKS(POLL_INTERVAL_MS)) {
            ronda_state_t st;
            ronda_state_get(&st);
            if (st.wifi_connected && !st.scan_in_progress) {
                exec_poll_status();
            }
            last_poll_tick = xTaskGetTickCount();
        }
    }
}

/* ---------- Public API ---------- */

esp_err_t ronda_net_start(void)
{
    s_cmd_queue = xQueueCreate(16, sizeof(net_cmd_t));
    s_jpeg_lock = xSemaphoreCreateMutex();
    s_preview_buf = heap_caps_malloc(MAX_UPLOAD_JPEG_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_snap_buf = heap_caps_malloc(MAX_UPLOAD_JPEG_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_http_resp_buf = heap_caps_malloc(HTTP_RESP_BUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!s_cmd_queue || !s_jpeg_lock || !s_preview_buf || !s_snap_buf || !s_http_resp_buf) {
        ESP_LOGE(TAG, "Allocate networking buffers failed");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_netif_create_default_wifi_sta();

    wifi_init_config_t wifi_init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wifi_init_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    (void)configure_wifi_credentials();

    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start failed: %s", esp_err_to_name(err));
        return err;
    }
    s_wifi_started = true;

    BaseType_t ok = xTaskCreate(ronda_net_task, "ronda_net", 12288, NULL, 4, NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "RondaAI networking started (server=%s)", RONDA_SERVER_BASE_URL);
    return ESP_OK;
}

static void enqueue_cmd(const net_cmd_t *cmd, bool front)
{
    if (!s_cmd_queue || !cmd) {
        return;
    }
    if (front) {
        (void)xQueueSendToFront(s_cmd_queue, cmd, 0);
    } else {
        (void)xQueueSend(s_cmd_queue, cmd, 0);
    }
}

void ronda_net_reconnect(void)
{
    if (!s_wifi_started) {
        return;
    }
    net_cmd_t cmd = { .type = NET_CMD_WIFI_RECONNECT };
    enqueue_cmd(&cmd, true);
}

void ronda_net_request_sync_device(void)
{
    net_cmd_t cmd = { .type = NET_CMD_SYNC_DEVICE };
    enqueue_cmd(&cmd, false);
}

void ronda_net_request_poll(void)
{
    net_cmd_t cmd = { .type = NET_CMD_POLL_STATUS };
    enqueue_cmd(&cmd, false);
}

void ronda_net_request_ai_toggle(bool enabled)
{
    net_cmd_t cmd = { .type = NET_CMD_AI_TOGGLE, .flag = enabled };
    enqueue_cmd(&cmd, true);
}

void ronda_net_request_explain_owner(void)
{
    net_cmd_t cmd = { .type = NET_CMD_EXPLAIN_OWNER };
    enqueue_cmd(&cmd, true);
}

void ronda_net_request_toggle_checklist(int item_index, ronda_chk_status_t status)
{
    net_cmd_t cmd = {
        .type = NET_CMD_TOGGLE_CHECKLIST,
        .index = item_index,
        .status = status,
    };
    enqueue_cmd(&cmd, false);
}

bool ronda_net_is_preview_busy(void)
{
    return s_preview_busy;
}

bool ronda_net_submit_preview_jpeg(const uint8_t *jpeg_data, size_t jpeg_size)
{
    if (!jpeg_data || jpeg_size == 0 || jpeg_size > MAX_UPLOAD_JPEG_SIZE || s_preview_busy) {
        return false;
    }
    if (!s_jpeg_lock || !s_preview_buf) {
        return false;
    }
    s_preview_busy = true;
    xSemaphoreTake(s_jpeg_lock, portMAX_DELAY);
    memcpy(s_preview_buf, jpeg_data, jpeg_size);
    s_preview_len = jpeg_size;
    xSemaphoreGive(s_jpeg_lock);

    net_cmd_t cmd = { .type = NET_CMD_PREVIEW_JPEG };
    if (xQueueSend(s_cmd_queue, &cmd, 0) != pdTRUE) {
        s_preview_busy = false;
        return false;
    }
    return true;
}

bool ronda_net_submit_snap_jpeg(const uint8_t *jpeg_data, size_t jpeg_size)
{
    if (!jpeg_data || jpeg_size == 0 || jpeg_size > MAX_UPLOAD_JPEG_SIZE) {
        return false;
    }
    if (!s_jpeg_lock || !s_snap_buf) {
        return false;
    }
    xSemaphoreTake(s_jpeg_lock, portMAX_DELAY);
    memcpy(s_snap_buf, jpeg_data, jpeg_size);
    s_snap_len = jpeg_size;
    xSemaphoreGive(s_jpeg_lock);

    net_cmd_t cmd = { .type = NET_CMD_SNAP_JPEG };
    enqueue_cmd(&cmd, true);
    return true;
}
