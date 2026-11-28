// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RONDA_SERVER_BASE_URL      "https://floyd-masters-fought-device.trycloudflare.com"
#define RONDA_SETUP_AP_SSID        "RondaAI-Setup"
#define RONDA_SETUP_AP_URL         "http://192.168.4.1"
#define RONDA_FIRMWARE_ID          "RondaAI-IoT-v2"
#define RONDA_FIRMWARE_LABEL       "RondaAI IoT v2.0"
#define RONDA_HARDWARE_LABEL       "ESP-Mosaico S31"
#define RONDA_AGORA_CHANNEL        "ronda-dbkl-unit01"

#define RONDA_CHECKLIST_COUNT      6
#define RONDA_LANG_COUNT           4

typedef enum {
    RONDA_SCREEN_MAIN = 0,
    RONDA_SCREEN_CAMERA,
    RONDA_SCREEN_CHECKLIST,
    RONDA_SCREEN_SETTINGS,
} ronda_screen_t;

typedef enum {
    RONDA_CHK_OPEN = 0,
    RONDA_CHK_PASS,
    RONDA_CHK_VIOLATION,
} ronda_chk_status_t;

typedef struct {
    const char *id;
    const char *label;
} ronda_checklist_meta_t;

typedef struct {
    const char *code;
    const char *name;
    const char *display;
} ronda_lang_meta_t;

typedef struct {
    ronda_screen_t active_screen;

    /* Network */
    bool wifi_configured;
    bool wifi_connecting;
    bool wifi_connected;
    bool ap_mode_active;
    int8_t wifi_rssi;
    char wifi_ssid[33];
    char wifi_ip[20];
    char mac_str[20];
    char custom_ssid[33];
    char server_url[128];
    bool server_reachable;

    /* Settings (persisted in app NVS) */
    uint8_t volume;    /* 0..100 */
    uint8_t lang_idx;  /* 0..3 */

    /* RondaAI Live State */
    bool ai_online;
    char banner[160];
    char subtext[160];

    /* Camera & Scan State */
    bool camera_ready;
    bool scan_in_progress;
    bool scan_result_visible;
    char camera_status[64];
    char scan_banner[160];
    char scan_bylaw[120];
    char scan_severity[32];

    /* 6 Malaysian PBT Checklist Items */
    ronda_chk_status_t checklist[RONDA_CHECKLIST_COUNT];
} ronda_state_t;

extern const ronda_checklist_meta_t RONDA_CHECKLIST_META[RONDA_CHECKLIST_COUNT];
extern const ronda_lang_meta_t RONDA_LANG_META[RONDA_LANG_COUNT];

esp_err_t ronda_state_init(void);
void ronda_state_get(ronda_state_t *out);

void ronda_state_set_screen(ronda_screen_t screen);
ronda_screen_t ronda_state_get_screen(void);

void ronda_state_set_wifi(bool configured, bool connecting, bool connected,
                          const char *ssid, const char *ip, int8_t rssi);
void ronda_state_set_server_reachable(bool reachable);
void ronda_state_get_server_url(char *out, size_t out_size);
bool ronda_state_get_custom_wifi(char *ssid_out, size_t ssid_size,
                                 char *pass_out, size_t pass_size);
esp_err_t ronda_state_set_wifi_and_url(const char *ssid, const char *pass, const char *server_url);
void ronda_state_set_ap_mode(bool active);
bool ronda_state_is_ap_mode(void);

uint8_t ronda_state_set_volume(int new_volume);
uint8_t ronda_state_set_language(uint8_t lang_idx);
bool ronda_state_set_language_by_code(const char *code);

void ronda_state_set_ai_online(bool online);
void ronda_state_set_banner(const char *banner, const char *subtext);

void ronda_state_set_camera(bool ready, const char *status);
void ronda_state_set_scan_progress(bool in_progress, const char *status);
void ronda_state_set_scan_result(const char *banner, const char *bylaw, const char *severity);
void ronda_state_clear_scan_result(void);

ronda_chk_status_t ronda_state_cycle_checklist(int index);
bool ronda_state_set_checklist_by_id(const char *item_id, ronda_chk_status_t status);
const char *ronda_chk_status_str(ronda_chk_status_t status);
ronda_chk_status_t ronda_chk_status_from_str(const char *str);

/* Hardware audio codec & haptic helpers */
esp_err_t ronda_audio_init(void);
void ronda_audio_apply_volume(uint8_t volume);
void ronda_haptic_pulse(uint32_t duration_ms, uint8_t strength_pct);

#ifdef __cplusplus
}
#endif
