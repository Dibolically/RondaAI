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
#include "esp_http_server.h"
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

#define HTTP_RESP_BUF_SIZE        4096
#define MAX_UPLOAD_JPEG_SIZE      (160 * 1024)
#define POLL_INTERVAL_MS          3500
#define WIFI_RETRY_MIN_MS         2000
#define WIFI_RETRY_MAX_MS         10000
#define MAX_SCAN_APS              16
#define PORTAL_POST_MAX_LEN       1024

typedef enum {
    NET_CMD_SYNC_DEVICE = 0,
    NET_CMD_POLL_STATUS,
    NET_CMD_AI_TOGGLE,
    NET_CMD_EXPLAIN_OWNER,
    NET_CMD_TOGGLE_CHECKLIST,
    NET_CMD_SNAP_JPEG,
    NET_CMD_WIFI_RECONNECT,
    NET_CMD_TOGGLE_SETUP_AP,
    NET_CMD_AP_STOP_AND_CONNECT,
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

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool is_open;
} scanned_ap_t;

static QueueHandle_t s_cmd_queue;
static SemaphoreHandle_t s_jpeg_lock;
static SemaphoreHandle_t s_scan_lock;
static uint8_t *s_snap_buf;
static size_t s_snap_len;
static char *s_http_resp_buf;

static esp_netif_t *s_ap_netif;
static httpd_handle_t s_httpd;
static volatile bool s_ap_active;
static scanned_ap_t s_scan_aps[MAX_SCAN_APS];
static size_t s_scan_ap_count;

static bool s_wifi_started;
static bool s_wifi_has_creds;
static bool s_using_fallback_hotspot;
static bool s_try_trimmed_ssid;
static char s_current_ssid[33];
static uint32_t s_reconnect_delay_ms = WIFI_RETRY_MIN_MS;
static TickType_t s_next_reconnect_tick;
static volatile bool s_want_reconnect;

static void enqueue_cmd(const net_cmd_t *cmd, bool front);

/* ---------- Dynamic Endpoint & Minimal Zero-Dependency JSON Helpers ---------- */

static void build_device_endpoint_url(char *out, size_t out_size)
{
    char base[128];
    ronda_state_get_server_url(base, sizeof(base));
    snprintf(out, out_size, "%s/api/device", base);
}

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

/* ---------- HTTP Client Core (Auto HTTPS TLS Bundle or Plain HTTP) ---------- */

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

    bool is_https = (url && strncasecmp(url, "https://", 8) == 0);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = timeout_ms,
        .event_handler = http_event_handler,
        .user_data = &acc,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
        .crt_bundle_attach = is_https ? esp_crt_bundle_attach : NULL,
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

/* ---------- Wi-Fi Lifecycle & 3-Tier Universal Credentials ---------- */

static bool apply_sta_config(const char *ssid, const char *pass, bool pmf_capable)
{
    wifi_config_t wifi_cfg = {0};
    strlcpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid));
    if (pass) {
        strlcpy((char *)wifi_cfg.sta.password, pass, sizeof(wifi_cfg.sta.password));
    }
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wifi_cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wifi_cfg.sta.pmf_cfg.capable = pmf_capable;
    wifi_cfg.sta.pmf_cfg.required = false;

    strlcpy(s_current_ssid, ssid, sizeof(s_current_ssid));
    (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    mbedtls_platform_zeroize(&wifi_cfg, sizeof(wifi_cfg));
    if (err == ESP_OK) {
        s_wifi_has_creds = true;
        ronda_state_set_wifi(true, true, false, s_current_ssid, "Connecting...", 0);
        return true;
    }
    return false;
}

static bool configure_wifi_credentials(void)
{
    /* Priority 1: Saved custom_ssid / custom_pass in "ronda_cfg" NVS */
    char custom_ssid[33] = {0};
    char custom_pass[65] = {0};
    if (ronda_state_get_custom_wifi(custom_ssid, sizeof(custom_ssid),
                                    custom_pass, sizeof(custom_pass)) &&
        custom_ssid[0] != '\0') {
        bool ok = apply_sta_config(custom_ssid, custom_pass, true);
        mbedtls_platform_zeroize(custom_pass, sizeof(custom_pass));
        if (ok) {
            s_using_fallback_hotspot = false;
            ESP_LOGI(TAG, "Configured Wi-Fi STA from ronda_cfg NVS: '%s'", custom_ssid);
            return true;
        }
    }
    mbedtls_platform_zeroize(custom_pass, sizeof(custom_pass));

    /* Priority 2: Saved Vibe Mode shared Wi-Fi (app_config_load_wifi) */
    app_config_wifi_t shared_wifi;
    memset(&shared_wifi, 0, sizeof(shared_wifi));
    if (app_config_load_wifi(&shared_wifi) == ESP_OK && shared_wifi.ssid[0] != '\0') {
        bool ok = apply_sta_config(shared_wifi.ssid, shared_wifi.password, true);
        mbedtls_platform_zeroize(&shared_wifi, sizeof(shared_wifi));
        if (ok) {
            s_using_fallback_hotspot = false;
            ESP_LOGI(TAG, "Configured Wi-Fi STA from Vibe Mode shared config: '%s'", s_current_ssid);
            return true;
        }
    }
    mbedtls_platform_zeroize(&shared_wifi, sizeof(shared_wifi));

    /* Priority 3: Fallback hotspot "" / "" with "" /* set via RondaAI-Setup AP */ */
    const char *fallback_ssid = s_try_trimmed_ssid ? "" : "";
    if (apply_sta_config(fallback_ssid, "" /* set via RondaAI-Setup AP */, false)) {
        s_using_fallback_hotspot = true;
        ESP_LOGI(TAG, "Configured Wi-Fi STA for fallback hotspot: '%s' (len=%u)",
                 fallback_ssid, (unsigned)strlen(fallback_ssid));
        return true;
    }

    s_wifi_has_creds = false;
    s_using_fallback_hotspot = false;
    strlcpy(s_current_ssid, "Tap Setup Wi-Fi", sizeof(s_current_ssid));
    ronda_state_set_wifi(false, false, false, s_current_ssid, "No Wi-Fi Creds", 0);
    return false;
}

/* ---------- Universal Setup Portal Helpers (HTML Escape, URL Decode, AP Scan) ---------- */

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, size_t src_len, char *dst, size_t dst_size)
{
    if (!dst || dst_size == 0) {
        return;
    }
    size_t j = 0;
    for (size_t i = 0; i < src_len && j + 1 < dst_size; ++i) {
        if (src[i] == '+') {
            dst[j++] = ' ';
        } else if (src[i] == '%' && i + 2 < src_len) {
            int hi = hex_val(src[i + 1]);
            int lo = hex_val(src[i + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[j++] = (char)((hi << 4) | lo);
                i += 2;
            } else {
                dst[j++] = src[i];
            }
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static void html_escape(const char *src, char *dst, size_t dst_size)
{
    if (!dst || dst_size == 0) {
        return;
    }
    size_t j = 0;
    if (src) {
        for (size_t i = 0; src[i] != '\0'; ++i) {
            const char *rep = NULL;
            switch (src[i]) {
            case '&':  rep = "&amp;";  break;
            case '<':  rep = "&lt;";   break;
            case '>':  rep = "&gt;";   break;
            case '"':  rep = "&quot;"; break;
            case '\'': rep = "&#39;";  break;
            default:   break;
            }
            if (rep) {
                size_t rlen = strlen(rep);
                if (j + rlen >= dst_size) {
                    break;
                }
                memcpy(dst + j, rep, rlen);
                j += rlen;
            } else {
                if (j + 1 >= dst_size) {
                    break;
                }
                dst[j++] = src[i];
            }
        }
    }
    dst[j] = '\0';
}

static void parse_form_field(const char *body, const char *key, char *out, size_t out_size)
{
    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if (!body || !key || !key[0]) {
        return;
    }

    size_t key_len = strlen(key);
    const char *p = body;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t seg_len = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', seg_len);
        if (eq) {
            size_t klen = (size_t)(eq - p);
            if (klen == key_len && strncmp(p, key, key_len) == 0) {
                const char *val = eq + 1;
                size_t vlen = seg_len - klen - 1;
                url_decode(val, vlen, out, out_size);
                return;
            }
        }
        if (!amp) {
            break;
        }
        p = amp + 1;
    }
}

static int compare_ap_rssi_desc(const void *a, const void *b)
{
    const scanned_ap_t *pa = (const scanned_ap_t *)a;
    const scanned_ap_t *pb = (const scanned_ap_t *)b;
    return (int)pb->rssi - (int)pa->rssi;
}

static void scan_nearby_aps(void)
{
    wifi_scan_config_t scan_cfg = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = false,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
    };

    esp_err_t err = esp_wifi_scan_start(&scan_cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi scan failed: %s", esp_err_to_name(err));
        return;
    }

    uint16_t ap_num = 0;
    if (esp_wifi_scan_get_ap_num(&ap_num) != ESP_OK) {
        return;
    }
    if (ap_num == 0) {
        (void)esp_wifi_clear_ap_list();
        xSemaphoreTake(s_scan_lock, portMAX_DELAY);
        s_scan_ap_count = 0;
        xSemaphoreGive(s_scan_lock);
        return;
    }

    uint16_t fetch_num = ap_num > 32 ? 32 : ap_num;
    wifi_ap_record_t *records = calloc(fetch_num, sizeof(wifi_ap_record_t));
    if (!records) {
        (void)esp_wifi_clear_ap_list();
        return;
    }

    if (esp_wifi_scan_get_ap_records(&fetch_num, records) != ESP_OK) {
        free(records);
        return;
    }

    scanned_ap_t dedup[MAX_SCAN_APS];
    size_t count = 0;

    for (uint16_t i = 0; i < fetch_num; ++i) {
        const char *ssid = (const char *)records[i].ssid;
        if (ssid[0] == '\0' || strcmp(ssid, RONDA_SETUP_AP_SSID) == 0) {
            continue;
        }

        bool found = false;
        for (size_t j = 0; j < count; ++j) {
            if (strcmp(dedup[j].ssid, ssid) == 0) {
                if (records[i].rssi > dedup[j].rssi) {
                    dedup[j].rssi = records[i].rssi;
                }
                found = true;
                break;
            }
        }
        if (!found && count < MAX_SCAN_APS) {
            strlcpy(dedup[count].ssid, ssid, sizeof(dedup[count].ssid));
            dedup[count].rssi = records[i].rssi;
            dedup[count].is_open = (records[i].authmode == WIFI_AUTH_OPEN);
            count++;
        }
    }
    free(records);

    if (count > 1) {
        qsort(dedup, count, sizeof(scanned_ap_t), compare_ap_rssi_desc);
    }

    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    memcpy(s_scan_aps, dedup, count * sizeof(scanned_ap_t));
    s_scan_ap_count = count;
    xSemaphoreGive(s_scan_lock);

    ESP_LOGI(TAG, "Scanned %u nearby 2.4 GHz Wi-Fi networks", (unsigned)count);
}

/* ---------- Setup Portal HTTP Handlers ---------- */

static esp_err_t portal_get_root_handler(httpd_req_t *req)
{
    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen > 0 && qlen < 64) {
        char qbuf[64] = {0};
        if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) == ESP_OK &&
            strstr(qbuf, "rescan=1") != NULL) {
            scan_nearby_aps();
        }
    }

    char cur_url[128] = {0};
    char esc_url[256] = {0};
    ronda_state_get_server_url(cur_url, sizeof(cur_url));
    html_escape(cur_url, esc_url, sizeof(esc_url));

    ronda_state_t st;
    ronda_state_get(&st);
    char cur_ssid_esc[128] = {0};
    const char *active_ssid = st.custom_ssid[0] ? st.custom_ssid : st.wifi_ssid;
    html_escape(active_ssid, cur_ssid_esc, sizeof(cur_ssid_esc));

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    static const char HTML_HEAD[] =
        "<!doctype html><html lang='en'><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>RondaAI Setup</title><style>"
        "*{box-sizing:border-box;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif}"
        "body{margin:0;background:#F6F6F3;color:#141413;padding:18px}"
        ".card{max-width:440px;margin:0 auto;background:#FFF;border:1px solid #E2DFD7;border-radius:18px;padding:20px}"
        "h1{margin:0 0 4px;font-size:24px;letter-spacing:-.02em}h1 span{color:#FF4C01}"
        ".sub{margin:0 0 16px;font-size:13px;color:#615F59}"
        ".sec{display:flex;justify-content:space-between;align-items:center;margin:14px 0 8px}"
        ".lbl{font-size:12px;font-weight:700;text-transform:uppercase;letter-spacing:.05em;color:#615F59}"
        ".rescan{font-size:12px;font-weight:600;color:#FF4C01;text-decoration:none}"
        ".aps{display:flex;flex-direction:column;gap:6px;max-height:190px;overflow-y:auto;margin-bottom:14px}"
        ".ap{display:flex;justify-content:space-between;align-items:center;width:100%;padding:10px 12px;"
        "background:#F6F6F3;border:1px solid #E2DFD7;border-radius:10px;color:#141413;font-size:14px;cursor:pointer;text-align:left}"
        ".ap:active,.ap.sel{border-color:#FF4C01;background:#FFE6DC}"
        ".meta{font-size:12px;color:#615F59;white-space:nowrap;margin-left:8px}"
        "label{display:block;font-size:13px;font-weight:600;margin:12px 0 5px}"
        "input{width:100%;padding:11px 12px;border:1px solid #D8D4CA;border-radius:10px;font-size:15px;background:#FFF;color:#141413}"
        "input:focus{outline:none;border-color:#FF4C01}"
        ".hint{font-size:11px;color:#615F59;margin-top:4px}"
        "button.cta{margin-top:18px;width:100%;padding:14px;border:0;border-radius:12px;background:#FF4C01;"
        "color:#FFF;font-size:16px;font-weight:700;cursor:pointer}"
        "button.cta:active{background:#DF3E00}"
        "</style></head><body><div class='card'>"
        "<h1>Ronda<span>AI</span> Setup</h1>"
        "<p class='sub'>ESP-Mosaico S31 &middot; Universal Wi-Fi &amp; Cloudflared URL</p>"
        "<div class='sec'><span class='lbl'>Nearby 2.4 GHz Wi-Fi</span>"
        "<a class='rescan' href='/?rescan=1'>&#8635; Rescan</a></div><div class='aps'>";

    httpd_resp_sendstr_chunk(req, HTML_HEAD);

    scanned_ap_t local_aps[MAX_SCAN_APS];
    size_t ap_count = 0;
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    ap_count = s_scan_ap_count;
    if (ap_count > 0) {
        memcpy(local_aps, s_scan_aps, ap_count * sizeof(scanned_ap_t));
    }
    xSemaphoreGive(s_scan_lock);

    if (ap_count == 0) {
        httpd_resp_sendstr_chunk(req,
            "<div class='hint'>No 2.4 GHz networks found yet. Tap Rescan or type SSID below.</div>");
    } else {
        for (size_t i = 0; i < ap_count; ++i) {
            char esc_ssid[140];
            char item_html[512];
            html_escape(local_aps[i].ssid, esc_ssid, sizeof(esc_ssid));
            snprintf(item_html, sizeof(item_html),
                     "<button type='button' class='ap' data-ssid=\"%s\" onclick='pick(this)'>"
                     "<span>%s</span><span class='meta'>%s %d dBm</span></button>",
                     esc_ssid, esc_ssid,
                     local_aps[i].is_open ? "Open" : "WPA",
                     (int)local_aps[i].rssi);
            httpd_resp_sendstr_chunk(req, item_html);
        }
    }

    httpd_resp_sendstr_chunk(req,
        "</div><form method='POST' action='/save'>"
        "<label for='ssid'>Wi-Fi SSID</label>"
        "<input id='ssid' name='ssid' maxlength='32' autocomplete='off' "
        "placeholder='Tap above or keep: ");
    httpd_resp_sendstr_chunk(req, cur_ssid_esc);
    httpd_resp_sendstr_chunk(req,
        "'><div class='hint'>Leave blank to keep current Wi-Fi and update URL only.</div>"
        "<label for='pass'>Wi-Fi Password</label>"
        "<input id='pass' name='pass' type='password' maxlength='64' autocomplete='off' "
        "placeholder='Leave blank for open Wi-Fi'>"
        "<label for='url'>Cloudflared / Server URL</label>"
        "<input id='url' name='url' maxlength='127' required value=\"");
    httpd_resp_sendstr_chunk(req, esc_url);
    httpd_resp_sendstr_chunk(req,
        "\" placeholder='https://xxxx.trycloudflare.com'>"
        "<button class='cta' type='submit'>Save &amp; Connect</button>"
        "</form></div>"
        "<script>function pick(el){"
        "document.querySelectorAll('.ap').forEach(function(b){b.classList.remove('sel');});"
        "el.classList.add('sel');"
        "document.getElementById('ssid').value=el.getAttribute('data-ssid');"
        "document.getElementById('pass').focus();}</script></body></html>");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

static esp_err_t portal_post_save_handler(httpd_req_t *req)
{
    size_t content_len = req->content_len;
    if (content_len == 0 || content_len > PORTAL_POST_MAX_LEN) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form payload");
        return ESP_FAIL;
    }

    char *body = calloc(1, content_len + 1);
    if (!body) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }

    size_t received = 0;
    int retries = 0;
    while (received < content_len) {
        int ret = httpd_req_recv(req, body + received, content_len - received);
        if (ret > 0) {
            received += (size_t)ret;
        } else if (ret == HTTPD_SOCK_ERR_TIMEOUT && retries < 3) {
            retries++;
            continue;
        } else {
            free(body);
            return ESP_FAIL;
        }
    }
    body[received] = '\0';

    char ssid[33] = {0};
    char pass[65] = {0};
    char url[128] = {0};
    parse_form_field(body, "ssid", ssid, sizeof(ssid));
    parse_form_field(body, "pass", pass, sizeof(pass));
    parse_form_field(body, "url", url, sizeof(url));

    mbedtls_platform_zeroize(body, content_len + 1);
    free(body);

    (void)ronda_state_set_wifi_and_url(ssid, pass, url);
    mbedtls_platform_zeroize(pass, sizeof(pass));

    char final_url[128] = {0};
    ronda_state_get_server_url(final_url, sizeof(final_url));

    char target_ssid[33] = {0};
    if (ssid[0] != '\0') {
        strlcpy(target_ssid, ssid, sizeof(target_ssid));
    } else {
        ronda_state_t st;
        ronda_state_get(&st);
        strlcpy(target_ssid, st.custom_ssid[0] ? st.custom_ssid : st.wifi_ssid, sizeof(target_ssid));
    }

    char esc_ssid[140] = {0};
    char esc_url[256] = {0};
    html_escape(target_ssid, esc_ssid, sizeof(esc_ssid));
    html_escape(final_url, esc_url, sizeof(esc_url));

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr_chunk(req,
        "<!doctype html><html lang='en'><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Saved - RondaAI</title><style>"
        "body{margin:0;padding:24px;background:#F6F6F3;color:#141413;"
        "font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif}"
        ".card{max-width:420px;margin:32px auto;background:#FFF;border:2px solid #FF4C01;"
        "border-radius:18px;padding:24px;text-align:center}"
        "h1{margin:0 0 10px;color:#FF4C01;font-size:22px}"
        "p{margin:6px 0;font-size:15px;word-break:break-all}"
        ".muted{color:#615F59;font-size:13px;margin-top:14px}"
        "</style></head><body><div class='card'>"
        "<h1>Saved!</h1><p><strong>Connecting to ");
    httpd_resp_sendstr_chunk(req, esc_ssid);
    httpd_resp_sendstr_chunk(req, "...</strong></p><p class='muted'>Server: ");
    httpd_resp_sendstr_chunk(req, esc_url);
    httpd_resp_sendstr_chunk(req,
        "</p><p class='muted'>Setup hotspot is closing. You can close this page and check the ESP-Mosaico screen.</p>"
        "</div></body></html>");
    httpd_resp_sendstr_chunk(req, NULL);

    /* Schedule AP shutdown + STA connect asynchronously so TCP response flushes cleanly */
    net_cmd_t cmd = { .type = NET_CMD_AP_STOP_AND_CONNECT };
    enqueue_cmd(&cmd, true);
    return ESP_OK;
}

static esp_err_t portal_fallback_handler(httpd_req_t *req)
{
    if (strcmp(req->uri, "/favicon.ico") == 0) {
        httpd_resp_set_status(req, "204 No Content");
        httpd_resp_send(req, NULL, 0);
        return ESP_OK;
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", RONDA_SETUP_AP_URL "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t start_portal_httpd(void)
{
    if (s_httpd) {
        return ESP_OK;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.stack_size = 8192;
    cfg.max_open_sockets = 5;
    cfg.max_uri_handlers = 6;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;

    esp_err_t err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        s_httpd = NULL;
        return err;
    }

    const httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = portal_get_root_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t save_uri = {
        .uri = "/save",
        .method = HTTP_POST,
        .handler = portal_post_save_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t fallback_uri = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = portal_fallback_handler,
        .user_ctx = NULL,
    };

    (void)httpd_register_uri_handler(s_httpd, &root_uri);
    (void)httpd_register_uri_handler(s_httpd, &save_uri);
    (void)httpd_register_uri_handler(s_httpd, &fallback_uri);
    return ESP_OK;
}

static void stop_portal_httpd(void)
{
    if (s_httpd) {
        (void)httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

static void exec_start_setup_ap(void)
{
    if (s_ap_active) {
        return;
    }
    ESP_LOGI(TAG, "Starting Universal Setup Portal AP '%s' (%s)",
             RONDA_SETUP_AP_SSID, RONDA_SETUP_AP_URL);

    s_ap_active = true;
    s_want_reconnect = false;
    ronda_state_set_ap_mode(true);
    ronda_ui_request_refresh();

    /* Pause STA association while scanning & serving SoftAP so channel 1 stays rock-solid */
    (void)esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));

    /* Scan nearby 2.4 GHz networks before starting SoftAP beacon */
    scan_nearby_aps();

    wifi_config_t ap_cfg = {0};
    strlcpy((char *)ap_cfg.ap.ssid, RONDA_SETUP_AP_SSID, sizeof(ap_cfg.ap.ssid));
    ap_cfg.ap.ssid_len = (uint8_t)strlen(RONDA_SETUP_AP_SSID);
    ap_cfg.ap.channel = 1;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    ap_cfg.ap.pmf_cfg.required = false;

    (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    }
    if (err == ESP_OK) {
        err = start_portal_httpd();
    }

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start Setup AP portal: %s", esp_err_to_name(err));
        stop_portal_httpd();
        (void)esp_wifi_set_mode(WIFI_MODE_STA);
        s_ap_active = false;
        ronda_state_set_ap_mode(false);
        if (configure_wifi_credentials()) {
            (void)esp_wifi_connect();
        }
    }
    ronda_ui_request_refresh();
}

static void exec_stop_setup_ap(bool reconnect_sta)
{
    if (!s_ap_active && !s_httpd) {
        return;
    }
    ESP_LOGI(TAG, "Stopping Setup Portal AP '%s'", RONDA_SETUP_AP_SSID);

    stop_portal_httpd();
    (void)esp_wifi_set_mode(WIFI_MODE_STA);
    s_ap_active = false;
    ronda_state_set_ap_mode(false);

    if (reconnect_sta) {
        s_reconnect_delay_ms = WIFI_RETRY_MIN_MS;
        s_want_reconnect = false;
        s_try_trimmed_ssid = false;
        (void)esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(150));
        if (configure_wifi_credentials()) {
            (void)esp_wifi_connect();
        }
    }
    ronda_ui_request_refresh();
}

/* ---------- Wi-Fi & IP Event Handler ---------- */

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            if (s_wifi_has_creds && !s_ap_active) {
                (void)esp_wifi_connect();
            }
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            if (s_ap_active) {
                /* Expected disconnect while Setup AP portal is active */
                ronda_state_set_wifi(s_wifi_has_creds, false, false,
                                     s_current_ssid, "AP Setup Mode", 0);
                ronda_ui_request_refresh();
                return;
            }
            const wifi_event_sta_disconnected_t *disc = (const wifi_event_sta_disconnected_t *)event_data;
            int reason = disc ? (int)disc->reason : -1;
            char st_msg[24];
            snprintf(st_msg, sizeof(st_msg), "Retry (r=%d)", reason);
            ESP_LOGW(TAG, "Wi-Fi disconnected reason=%d; scheduling reconnect in %" PRIu32 " ms",
                     reason, s_reconnect_delay_ms);
            ronda_state_set_wifi(s_wifi_has_creds, s_wifi_has_creds, false,
                                 s_current_ssid, st_msg, 0);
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
        } else if (event_id == WIFI_EVENT_AP_START) {
            ESP_LOGI(TAG, "SoftAP '%s' started on %s", RONDA_SETUP_AP_SSID, RONDA_SETUP_AP_URL);
        } else if (event_id == WIFI_EVENT_AP_STOP) {
            ESP_LOGI(TAG, "SoftAP '%s' stopped", RONDA_SETUP_AP_SSID);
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
        ESP_LOGI(TAG, "Wi-Fi connected! SSID='%s' IP=%s RSSI=%d", s_current_ssid, ip_str, rssi);
        ronda_ui_request_refresh();

        /* Immediately sync device profile + fetch latest dashboard status */
        ronda_net_request_sync_device();
        ronda_net_request_poll();
    }
}

/* ---------- HTTP Action Handlers (Snap-Only + Lightweight Sync) ---------- */

static void exec_sync_device(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected || s_ap_active) {
        return;
    }

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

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
    esp_err_t err = http_request(HTTP_METHOD_POST, endpoint, "application/json",
                                 payload, (size_t)len, 4500, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        ESP_LOGI(TAG, "Device sync OK (%d) -> %s", status, endpoint);
    } else {
        ronda_state_set_server_reachable(false);
        ESP_LOGW(TAG, "Device sync failed: err=%s http=%d url=%s",
                 esp_err_to_name(err), status, endpoint);
    }
    ronda_ui_request_refresh();
}

static void exec_poll_status(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.wifi_connected || s_ap_active) {
        return;
    }

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_GET, endpoint, NULL,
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
    if (!st.wifi_connected || s_ap_active) {
        ronda_state_set_banner("Wi-Fi Offline", "Connect Wi-Fi to start Agora AI");
        ronda_ui_request_refresh();
        return;
    }

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];
    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"ai_toggle\",\"enabled\":%s,\"language\":\"%s\",\"channel\":\"%s\"}",
                       enabled ? "true" : "false", lang->code, RONDA_AGORA_CHANNEL);

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, endpoint, "application/json",
                                 payload, (size_t)len, 6000, &status,
                                 s_http_resp_buf, HTTP_RESP_BUF_SIZE);
    if (err == ESP_OK && status >= 200 && status < 300) {
        ronda_state_set_server_reachable(true);
        ronda_state_set_ai_online(enabled);
        apply_device_poll_json(s_http_resp_buf);
        ESP_LOGI(TAG, "Agora AI toggled -> %s (HTTP %d)", enabled ? "ON" : "OFF", status);
    } else {
        ronda_state_set_server_reachable(false);
        ronda_state_set_banner("Agora Sync Failed", "Check Server URL in Settings");
        ronda_ui_request_refresh();
    }
}

static void exec_explain_owner(void)
{
    ronda_state_t st;
    ronda_state_get(&st);
    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];

    if (!st.wifi_connected || s_ap_active) {
        ronda_state_set_banner("Wi-Fi Offline", "Reconnect Wi-Fi for Owner Readout");
        ronda_ui_request_refresh();
        return;
    }

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"explain_owner\",\"language\":\"%s\",\"language_name\":\"%s\"}",
                       lang->code, lang->name);

    char msg[128];
    snprintf(msg, sizeof(msg), "Reading violations in %s...", lang->name);
    ronda_state_set_banner("Owner Readout Requested", msg);
    ronda_ui_request_refresh();

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, endpoint, "application/json",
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
        ronda_state_set_banner("Readout Failed", "Server unreachable - check Settings URL");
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
    if (!st.wifi_connected || s_ap_active) {
        return;
    }

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

    char payload[192];
    int len = snprintf(payload, sizeof(payload),
                       "{\"action\":\"toggle_checklist\",\"itemId\":\"%s\",\"status\":\"%s\"}",
                       RONDA_CHECKLIST_META[idx].id, ronda_chk_status_str(st_val));

    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, endpoint, "application/json",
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

static void exec_snap_and_scan(void)
{
    ronda_state_t st;
    ronda_state_get(&st);

    size_t len = 0;
    xSemaphoreTake(s_jpeg_lock, portMAX_DELAY);
    len = s_snap_len;
    xSemaphoreGive(s_jpeg_lock);

    if (!st.wifi_connected || s_ap_active) {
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

    char endpoint[160];
    build_device_endpoint_url(endpoint, sizeof(endpoint));

    ESP_LOGI(TAG, "Uploading SNAP & SCAN JPEG (%u bytes) to %s", (unsigned)len, endpoint);
    int status = 0;
    esp_err_t err = http_request(HTTP_METHOD_POST, endpoint, "image/jpeg",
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
        snprintf(err_detail, sizeof(err_detail), "HTTP %d (%s) - check Settings URL",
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
    if (s_ap_active) {
        exec_stop_setup_ap(true);
        return;
    }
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
        if (!s_ap_active && s_want_reconnect &&
            (int32_t)(xTaskGetTickCount() - s_next_reconnect_tick) >= 0) {
            s_want_reconnect = false;
            if (s_using_fallback_hotspot) {
                s_try_trimmed_ssid = !s_try_trimmed_ssid;
            }
            if (configure_wifi_credentials()) {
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
            case NET_CMD_WIFI_RECONNECT:
                exec_wifi_reconnect();
                break;
            case NET_CMD_TOGGLE_SETUP_AP:
                if (s_ap_active) {
                    exec_stop_setup_ap(true);
                } else {
                    exec_start_setup_ap();
                }
                break;
            case NET_CMD_AP_STOP_AND_CONNECT:
                vTaskDelay(pdMS_TO_TICKS(700));
                exec_stop_setup_ap(true);
                break;
            default:
                break;
            }
        }

        /* Periodic lightweight status poll when connected, not scanning, and not in AP setup */
        if (!s_ap_active && (xTaskGetTickCount() - last_poll_tick) >= pdMS_TO_TICKS(POLL_INTERVAL_MS)) {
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
    s_scan_lock = xSemaphoreCreateMutex();
    s_snap_buf = heap_caps_malloc(MAX_UPLOAD_JPEG_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_http_resp_buf = heap_caps_malloc(HTTP_RESP_BUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!s_cmd_queue || !s_jpeg_lock || !s_scan_lock || !s_snap_buf || !s_http_resp_buf) {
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
    s_ap_netif = esp_netif_create_default_wifi_ap();
    (void)s_ap_netif;

    wifi_init_config_t wifi_init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wifi_init_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));
    (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    (void)esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    (void)esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW20);

    (void)configure_wifi_credentials();

    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start failed: %s", esp_err_to_name(err));
        return err;
    }
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
    s_wifi_started = true;

    BaseType_t ok = xTaskCreate(ronda_net_task, "ronda_net", 12288, NULL, 4, NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    char active_url[128];
    ronda_state_get_server_url(active_url, sizeof(active_url));
    ESP_LOGI(TAG, "RondaAI networking started (snap-only upload, server=%s)", active_url);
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

void ronda_net_toggle_setup_ap(void)
{
    if (!s_wifi_started) {
        return;
    }
    net_cmd_t cmd = { .type = NET_CMD_TOGGLE_SETUP_AP };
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
