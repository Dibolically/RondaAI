// SPDX-License-Identifier: Apache-2.0
#include "ronda_ui.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "bsp/display.h"
#include "esp_log.h"
#include "misc/cache/instance/lv_image_cache.h"
#include "ronda_cam.h"
#include "ronda_net.h"
#include "ronda_state.h"
#include "widgets/canvas/lv_canvas.h"

static const char *TAG = "ronda_ui";

/* Crisp White + Frosted Stone + Charcoal + International Orange (#FF4C01) */
#define COL_BG           lv_color_hex(0xF6F6F3)
#define COL_CARD         lv_color_hex(0xECEAE4)
#define COL_CARD_ACTIVE  lv_color_hex(0xE2DFD7)
#define COL_BORDER       lv_color_hex(0xD8D4CA)
#define COL_INK          lv_color_hex(0x141413)
#define COL_MUTED        lv_color_hex(0x615F59)
#define COL_ORANGE       lv_color_hex(0xFF4C01)
#define COL_ORANGE_SOFT  lv_color_hex(0xFFE6DC)
#define COL_GREEN        lv_color_hex(0x15803D)
#define COL_GREEN_SOFT   lv_color_hex(0xDCFCE7)
#define COL_RED          lv_color_hex(0xDC2626)
#define COL_RED_SOFT     lv_color_hex(0xFEE2E2)
#define COL_WHITE        lv_color_hex(0xFFFFFF)

typedef struct {
    lv_obj_t *scr_main;
    lv_obj_t *scr_camera;
    lv_obj_t *scr_checklist;
    lv_obj_t *scr_settings;

    /* Screen 1: Main Menu */
    lv_obj_t *main_wifi_pill;
    lv_obj_t *main_wifi_lbl;
    lv_obj_t *main_lang_lbl;
    lv_obj_t *main_agora_badge;
    lv_obj_t *main_agora_badge_lbl;
    lv_obj_t *main_server_lbl;
    lv_obj_t *main_banner_lbl;
    lv_obj_t *main_subtext_lbl;
    lv_obj_t *main_ai_switch;
    lv_obj_t *main_chk_sub_lbl;
    lv_obj_t *main_readout_sub_lbl;

    /* Screen 2: Camera Viewfinder */
    lv_obj_t *cam_status_pill;
    lv_obj_t *cam_status_lbl;
    lv_obj_t *cam_stream_lbl;
    lv_obj_t *cam_canvas;
    lv_obj_t *cam_no_hw_panel;
    lv_obj_t *cam_no_hw_lbl;
    lv_obj_t *cam_result_card;
    lv_obj_t *cam_result_sev_pill;
    lv_obj_t *cam_result_sev_lbl;
    lv_obj_t *cam_result_banner_lbl;
    lv_obj_t *cam_result_bylaw_lbl;
    lv_obj_t *cam_snap_btn;
    lv_obj_t *cam_snap_lbl;

    /* Screen 3: Checklist */
    lv_obj_t *chk_summary_lbl;
    lv_obj_t *chk_row_pill[RONDA_CHECKLIST_COUNT];
    lv_obj_t *chk_row_pill_lbl[RONDA_CHECKLIST_COUNT];
    lv_obj_t *chk_row_card[RONDA_CHECKLIST_COUNT];

    /* Screen 4: Settings */
    lv_obj_t *set_wifi_ssid_lbl;
    lv_obj_t *set_wifi_ip_lbl;
    lv_obj_t *set_wifi_badge;
    lv_obj_t *set_wifi_badge_lbl;
    lv_obj_t *set_vol_lbl;
    lv_obj_t *set_lang_name_lbl;
    lv_obj_t *set_lang_btn[RONDA_LANG_COUNT];
    lv_obj_t *set_lang_btn_lbl[RONDA_LANG_COUNT];
    lv_obj_t *set_about_ip_lbl;
    lv_obj_t *set_about_mac_lbl;

    uint16_t *cam_buf;
    int cam_w;
    int cam_h;
} ronda_ui_t;

static ronda_ui_t s_ui;
static volatile bool s_refresh_pending;
static volatile bool s_cam_frame_pending;
static bool s_syncing_widgets;

/* ---------- Helpers ---------- */

static void style_screen(lv_obj_t *scr)
{
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
}

static void style_card(lv_obj_t *obj, int radius)
{
    lv_obj_set_style_bg_color(obj, COL_CARD, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, COL_BORDER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static void style_btn_base(lv_obj_t *btn, lv_color_t bg, int radius)
{
    lv_obj_set_style_bg_color(btn, bg, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *create_header_divider(lv_obj_t *parent, int y)
{
    lv_obj_t *line = lv_obj_create(parent);
    lv_obj_set_size(line, 480, 1);
    lv_obj_set_pos(line, 0, y);
    lv_obj_set_style_bg_color(line, COL_BORDER, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_radius(line, 0, 0);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_SCROLLABLE);
    return line;
}

static void refresh_all_ui_locked(void);

static void switch_to_screen_locked(ronda_screen_t target)
{
    ronda_screen_t prev = ronda_state_get_screen();
    if (prev == RONDA_SCREEN_CAMERA && target != RONDA_SCREEN_CAMERA) {
        ronda_cam_set_active(false);
    }

    ronda_state_set_screen(target);

    if (target == RONDA_SCREEN_CAMERA) {
        ronda_state_clear_scan_result();
        ronda_cam_set_active(true);
    } else if (target == RONDA_SCREEN_MAIN || target == RONDA_SCREEN_CHECKLIST) {
        ronda_net_request_poll();
    }

    lv_obj_t *scr = s_ui.scr_main;
    switch (target) {
    case RONDA_SCREEN_CAMERA:    scr = s_ui.scr_camera; break;
    case RONDA_SCREEN_CHECKLIST: scr = s_ui.scr_checklist; break;
    case RONDA_SCREEN_SETTINGS:  scr = s_ui.scr_settings; break;
    case RONDA_SCREEN_MAIN:
    default:                     scr = s_ui.scr_main; break;
    }

    refresh_all_ui_locked();
    lv_screen_load(scr);
}

/* ---------- LVGL Event Callbacks ---------- */

static void on_open_camera(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(25, 65);
    switch_to_screen_locked(RONDA_SCREEN_CAMERA);
}

static void on_open_checklist(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(20, 55);
    switch_to_screen_locked(RONDA_SCREEN_CHECKLIST);
}

static void on_open_settings(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(20, 55);
    switch_to_screen_locked(RONDA_SCREEN_SETTINGS);
}

static void on_back_to_main(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(20, 55);
    switch_to_screen_locked(RONDA_SCREEN_MAIN);
}

static void on_ai_switch_changed(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED || s_syncing_widgets) return;
    bool checked = lv_obj_has_state(s_ui.main_ai_switch, LV_STATE_CHECKED);
    ronda_haptic_pulse(30, 75);
    ronda_state_set_ai_online(checked);
    ronda_state_set_banner(checked ? "Starting Agora AI..." : "Agora AI Standby",
                           checked ? "Connecting live voice channel ronda-dbkl-unit01"
                                   : "Voice assistant paused");
    refresh_all_ui_locked();
    ronda_net_request_ai_toggle(checked);
}

static void on_owner_readout(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(30, 70);
    ronda_net_request_explain_owner();
}

static void on_snap_scan(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(40, 85);
    ronda_cam_request_snap();
}

static void on_dismiss_scan_result(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_state_t st;
    ronda_state_get(&st);
    if (!st.scan_in_progress) {
        ronda_state_clear_scan_result();
        refresh_all_ui_locked();
    }
}

static void on_checklist_item_tap(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= RONDA_CHECKLIST_COUNT) return;

    ronda_chk_status_t next = ronda_state_cycle_checklist(idx);
    ronda_haptic_pulse(next == RONDA_CHK_VIOLATION ? 40 : 20, 65);
    refresh_all_ui_locked();
    ronda_net_request_toggle_checklist(idx, next);
}

static void on_wifi_reconnect_btn(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(25, 65);
    ronda_net_reconnect();
}

static void on_vol_minus(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_state_t st;
    ronda_state_get(&st);
    ronda_state_set_volume((int)st.volume - 10);
    ronda_haptic_pulse(15, 50);
    refresh_all_ui_locked();
    ronda_net_request_sync_device();
}

static void on_vol_plus(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_state_t st;
    ronda_state_get(&st);
    ronda_state_set_volume((int)st.volume + 10);
    ronda_haptic_pulse(15, 50);
    refresh_all_ui_locked();
    ronda_net_request_sync_device();
}

static void on_lang_select(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    uint8_t idx = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    ronda_state_set_language(idx);
    ronda_haptic_pulse(20, 60);
    refresh_all_ui_locked();
    ronda_net_request_sync_device();
}

static void on_main_lang_pill_tap(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_state_t st;
    ronda_state_get(&st);
    ronda_state_set_language((uint8_t)((st.lang_idx + 1U) % RONDA_LANG_COUNT));
    ronda_haptic_pulse(20, 60);
    refresh_all_ui_locked();
    ronda_net_request_sync_device();
}

/* ---------- Screen 1: Main Menu ---------- */

static void build_main_screen(void)
{
    s_ui.scr_main = lv_obj_create(NULL);
    style_screen(s_ui.scr_main);

    /* Top Header (y=0..64) */
    lv_obj_t *brand_ronda = lv_label_create(s_ui.scr_main);
    lv_label_set_text(brand_ronda, "Ronda");
    lv_obj_set_style_text_font(brand_ronda, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(brand_ronda, COL_INK, 0);
    lv_obj_set_pos(brand_ronda, 20, 16);

    lv_obj_t *brand_ai = lv_label_create(s_ui.scr_main);
    lv_label_set_text(brand_ai, "AI");
    lv_obj_set_style_text_font(brand_ai, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(brand_ai, COL_ORANGE, 0);
    lv_obj_set_pos(brand_ai, 114, 16);

    /* Live Wi-Fi Badge */
    s_ui.main_wifi_pill = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(s_ui.main_wifi_pill, 118, 34);
    lv_obj_set_pos(s_ui.main_wifi_pill, 224, 15);
    style_card(s_ui.main_wifi_pill, 17);
    lv_obj_set_style_pad_all(s_ui.main_wifi_pill, 0, 0);
    s_ui.main_wifi_lbl = lv_label_create(s_ui.main_wifi_pill);
    lv_obj_set_style_text_font(s_ui.main_wifi_lbl, &lv_font_montserrat_14, 0);
    lv_label_set_text(s_ui.main_wifi_lbl, "OFFLINE");
    lv_obj_center(s_ui.main_wifi_lbl);

    /* Owner Language Pill (tappable quick-cycle) */
    lv_obj_t *lang_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(lang_btn, 54, 34);
    lv_obj_set_pos(lang_btn, 350, 15);
    style_btn_base(lang_btn, COL_INK, 17);
    lv_obj_add_event_cb(lang_btn, on_main_lang_pill_tap, LV_EVENT_CLICKED, NULL);
    s_ui.main_lang_lbl = lv_label_create(lang_btn);
    lv_obj_set_style_text_font(s_ui.main_lang_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.main_lang_lbl, COL_WHITE, 0);
    lv_label_set_text(s_ui.main_lang_lbl, "EN");
    lv_obj_center(s_ui.main_lang_lbl);

    /* Touch Settings Icon Button */
    lv_obj_t *set_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(set_btn, 46, 40);
    lv_obj_set_pos(set_btn, 414, 12);
    style_btn_base(set_btn, COL_CARD, 12);
    lv_obj_set_style_border_width(set_btn, 1, 0);
    lv_obj_set_style_border_color(set_btn, COL_BORDER, 0);
    lv_obj_add_event_cb(set_btn, on_open_settings, LV_EVENT_CLICKED, NULL);
    lv_obj_t *set_ico = lv_label_create(set_btn);
    lv_label_set_text(set_ico, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(set_ico, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(set_ico, COL_INK, 0);
    lv_obj_center(set_ico);

    create_header_divider(s_ui.scr_main, 64);

    /* Live Vision AI + Agora Status Card (y=78..202) */
    lv_obj_t *status_card = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(status_card, 440, 124);
    lv_obj_set_pos(status_card, 20, 78);
    style_card(status_card, 16);
    lv_obj_set_style_pad_all(status_card, 14, 0);

    s_ui.main_agora_badge = lv_obj_create(status_card);
    lv_obj_set_size(s_ui.main_agora_badge, 178, 28);
    lv_obj_align(s_ui.main_agora_badge, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_radius(s_ui.main_agora_badge, 14, 0);
    lv_obj_set_style_border_width(s_ui.main_agora_badge, 0, 0);
    lv_obj_set_style_pad_all(s_ui.main_agora_badge, 0, 0);
    lv_obj_remove_flag(s_ui.main_agora_badge, LV_OBJ_FLAG_SCROLLABLE);
    s_ui.main_agora_badge_lbl = lv_label_create(s_ui.main_agora_badge);
    lv_obj_set_style_text_font(s_ui.main_agora_badge_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(s_ui.main_agora_badge_lbl, "AGORA AI: STANDBY");
    lv_obj_center(s_ui.main_agora_badge_lbl);

    s_ui.main_server_lbl = lv_label_create(status_card);
    lv_obj_set_style_text_font(s_ui.main_server_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_server_lbl, COL_MUTED, 0);
    lv_label_set_text(s_ui.main_server_lbl, "PBT UNIT 01");
    lv_obj_align(s_ui.main_server_lbl, LV_ALIGN_TOP_RIGHT, 0, 6);

    s_ui.main_banner_lbl = lv_label_create(status_card);
    lv_obj_set_width(s_ui.main_banner_lbl, 410);
    lv_obj_set_style_text_font(s_ui.main_banner_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.main_banner_lbl, COL_INK, 0);
    lv_label_set_long_mode(s_ui.main_banner_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_height(s_ui.main_banner_lbl, 48, 0);
    lv_label_set_text(s_ui.main_banner_lbl, "Ready for premises inspection");
    lv_obj_align(s_ui.main_banner_lbl, LV_ALIGN_TOP_LEFT, 0, 36);

    s_ui.main_subtext_lbl = lv_label_create(status_card);
    lv_obj_set_width(s_ui.main_subtext_lbl, 410);
    lv_obj_set_style_text_font(s_ui.main_subtext_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.main_subtext_lbl, COL_MUTED, 0);
    lv_label_set_long_mode(s_ui.main_subtext_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.main_subtext_lbl, "Tap Snap Evidence or toggle Agora AI");
    lv_obj_align(s_ui.main_subtext_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* Large International Orange CTA: Snap Evidence (y=214..292) */
    lv_obj_t *snap_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(snap_btn, 440, 78);
    lv_obj_set_pos(snap_btn, 20, 214);
    style_btn_base(snap_btn, COL_ORANGE, 18);
    lv_obj_set_style_bg_color(snap_btn, lv_color_hex(0xDF3E00), LV_STATE_PRESSED);
    lv_obj_add_event_cb(snap_btn, on_open_camera, LV_EVENT_CLICKED, NULL);

    lv_obj_t *snap_title = lv_label_create(snap_btn);
    lv_label_set_text(snap_title, LV_SYMBOL_IMAGE "   Snap Evidence");
    lv_obj_set_style_text_font(snap_title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(snap_title, COL_WHITE, 0);
    lv_obj_align(snap_title, LV_ALIGN_CENTER, 0, -10);

    lv_obj_t *snap_sub = lv_label_create(snap_btn);
    lv_label_set_text(snap_sub, "Live Viewfinder + Malaysian Law Vision AI");
    lv_obj_set_style_text_font(snap_sub, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(snap_sub, lv_color_hex(0xFFEAE0), 0);
    lv_obj_align(snap_sub, LV_ALIGN_CENTER, 0, 16);

    /* Interactive Switch Card: AI Assistant (Agora) (y=304..378) */
    lv_obj_t *ai_card = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(ai_card, 440, 74);
    lv_obj_set_pos(ai_card, 20, 304);
    style_card(ai_card, 16);
    lv_obj_set_style_pad_hor(ai_card, 18, 0);
    lv_obj_set_style_pad_ver(ai_card, 12, 0);

    lv_obj_t *ai_title = lv_label_create(ai_card);
    lv_label_set_text(ai_title, "AI Assistant (Agora)");
    lv_obj_set_style_text_font(ai_title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(ai_title, COL_INK, 0);
    lv_obj_align(ai_title, LV_ALIGN_TOP_LEFT, 0, 2);

    lv_obj_t *ai_sub = lv_label_create(ai_card);
    lv_label_set_text(ai_sub, "Live Conversational Legal Agent");
    lv_obj_set_style_text_font(ai_sub, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ai_sub, COL_MUTED, 0);
    lv_obj_align(ai_sub, LV_ALIGN_BOTTOM_LEFT, 0, -2);

    s_ui.main_ai_switch = lv_switch_create(ai_card);
    lv_obj_set_size(s_ui.main_ai_switch, 72, 38);
    lv_obj_align(s_ui.main_ai_switch, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, lv_color_hex(0xCBC7BD), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, COL_ORANGE, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, COL_WHITE, LV_PART_KNOB);
    lv_obj_add_event_cb(s_ui.main_ai_switch, on_ai_switch_changed, LV_EVENT_VALUE_CHANGED, NULL);

    /* Bottom 2 Action Buttons (y=390..464) */
    lv_obj_t *chk_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(chk_btn, 212, 74);
    lv_obj_set_pos(chk_btn, 20, 390);
    style_btn_base(chk_btn, COL_CARD, 16);
    lv_obj_set_style_border_width(chk_btn, 1, 0);
    lv_obj_set_style_border_color(chk_btn, COL_BORDER, 0);
    lv_obj_set_style_bg_color(chk_btn, COL_CARD_ACTIVE, LV_STATE_PRESSED);
    lv_obj_add_event_cb(chk_btn, on_open_checklist, LV_EVENT_CLICKED, NULL);

    lv_obj_t *chk_title = lv_label_create(chk_btn);
    lv_label_set_text(chk_title, LV_SYMBOL_LIST "  Checklist (6)");
    lv_obj_set_style_text_font(chk_title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(chk_title, COL_INK, 0);
    lv_obj_align(chk_title, LV_ALIGN_CENTER, 0, -10);

    s_ui.main_chk_sub_lbl = lv_label_create(chk_btn);
    lv_label_set_text(s_ui.main_chk_sub_lbl, "0 Pass | 0 Viol");
    lv_obj_set_style_text_font(s_ui.main_chk_sub_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_chk_sub_lbl, COL_MUTED, 0);
    lv_obj_align(s_ui.main_chk_sub_lbl, LV_ALIGN_CENTER, 0, 14);

    lv_obj_t *readout_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(readout_btn, 212, 74);
    lv_obj_set_pos(readout_btn, 248, 390);
    style_btn_base(readout_btn, COL_INK, 16);
    lv_obj_set_style_bg_color(readout_btn, lv_color_hex(0x2B2A27), LV_STATE_PRESSED);
    lv_obj_add_event_cb(readout_btn, on_owner_readout, LV_EVENT_CLICKED, NULL);

    lv_obj_t *readout_title = lv_label_create(readout_btn);
    lv_label_set_text(readout_title, LV_SYMBOL_VOLUME_MAX "  Owner Readout");
    lv_obj_set_style_text_font(readout_title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(readout_title, COL_WHITE, 0);
    lv_obj_align(readout_title, LV_ALIGN_CENTER, 0, -10);

    s_ui.main_readout_sub_lbl = lv_label_create(readout_btn);
    lv_label_set_text(s_ui.main_readout_sub_lbl, "Speak in English");
    lv_obj_set_style_text_font(s_ui.main_readout_sub_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_readout_sub_lbl, COL_ORANGE, 0);
    lv_obj_align(s_ui.main_readout_sub_lbl, LV_ALIGN_CENTER, 0, 14);
}

/* ---------- Screen 2: Live Camera Viewfinder ---------- */

static void build_camera_screen(void)
{
    s_ui.scr_camera = lv_obj_create(NULL);
    style_screen(s_ui.scr_camera);

    /* Top Bar (y=0..50) */
    lv_obj_t *title = lv_label_create(s_ui.scr_camera);
    lv_label_set_text(title, "Snap Evidence");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_set_pos(title, 20, 14);

    s_ui.cam_stream_lbl = lv_label_create(s_ui.scr_camera);
    lv_label_set_text(s_ui.cam_stream_lbl, "LAN SYNC");
    lv_obj_set_style_text_font(s_ui.cam_stream_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.cam_stream_lbl, COL_MUTED, 0);
    lv_obj_set_pos(s_ui.cam_stream_lbl, 226, 19);

    s_ui.cam_status_pill = lv_obj_create(s_ui.scr_camera);
    lv_obj_set_size(s_ui.cam_status_pill, 148, 30);
    lv_obj_set_pos(s_ui.cam_status_pill, 314, 11);
    lv_obj_set_style_radius(s_ui.cam_status_pill, 15, 0);
    lv_obj_set_style_border_width(s_ui.cam_status_pill, 0, 0);
    lv_obj_set_style_pad_all(s_ui.cam_status_pill, 0, 0);
    lv_obj_remove_flag(s_ui.cam_status_pill, LV_OBJ_FLAG_SCROLLABLE);
    s_ui.cam_status_lbl = lv_label_create(s_ui.cam_status_pill);
    lv_obj_set_style_text_font(s_ui.cam_status_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(s_ui.cam_status_lbl, "STARTING");
    lv_obj_center(s_ui.cam_status_lbl);

    /* Live Camera Viewport Frame (~444x314 px, clipped rounded frame) */
    lv_obj_t *viewport = lv_obj_create(s_ui.scr_camera);
    lv_obj_set_size(viewport, 444, 314);
    lv_obj_set_pos(viewport, 18, 54);
    lv_obj_set_style_bg_color(viewport, COL_INK, 0);
    lv_obj_set_style_bg_opa(viewport, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(viewport, 16, 0);
    lv_obj_set_style_border_width(viewport, 2, 0);
    lv_obj_set_style_border_color(viewport, COL_INK, 0);
    lv_obj_set_style_pad_all(viewport, 0, 0);
    lv_obj_set_style_clip_corner(viewport, true, 0);
    lv_obj_remove_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.cam_canvas = lv_canvas_create(viewport);
    lv_obj_set_size(s_ui.cam_canvas, s_ui.cam_w, s_ui.cam_h);
    lv_obj_align(s_ui.cam_canvas, LV_ALIGN_CENTER, 0, 0);
    lv_canvas_set_buffer(s_ui.cam_canvas, s_ui.cam_buf,
                         s_ui.cam_w, s_ui.cam_h, LV_COLOR_FORMAT_RGB565);

    /* Graceful No-Camera / Left H2 Overlay */
    s_ui.cam_no_hw_panel = lv_obj_create(viewport);
    lv_obj_set_size(s_ui.cam_no_hw_panel, 440, 310);
    lv_obj_center(s_ui.cam_no_hw_panel);
    lv_obj_set_style_bg_color(s_ui.cam_no_hw_panel, COL_INK, 0);
    lv_obj_set_style_bg_opa(s_ui.cam_no_hw_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.cam_no_hw_panel, 0, 0);
    lv_obj_remove_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cam_ico = lv_label_create(s_ui.cam_no_hw_panel);
    lv_label_set_text(cam_ico, LV_SYMBOL_IMAGE);
    lv_obj_set_style_text_font(cam_ico, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(cam_ico, COL_ORANGE, 0);
    lv_obj_align(cam_ico, LV_ALIGN_CENTER, 0, -34);

    s_ui.cam_no_hw_lbl = lv_label_create(s_ui.cam_no_hw_panel);
    lv_obj_set_width(s_ui.cam_no_hw_lbl, 380);
    lv_obj_set_style_text_align(s_ui.cam_no_hw_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_ui.cam_no_hw_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.cam_no_hw_lbl, COL_WHITE, 0);
    lv_label_set_long_mode(s_ui.cam_no_hw_lbl, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_ui.cam_no_hw_lbl, "Plug Camera into Left H2");
    lv_obj_align(s_ui.cam_no_hw_lbl, LV_ALIGN_CENTER, 0, 10);

    lv_obj_t *cam_hint = lv_label_create(s_ui.cam_no_hw_panel);
    lv_label_set_text(cam_hint, "Auto-detecting DVP Camera Subboard...");
    lv_obj_set_style_text_font(cam_hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(cam_hint, lv_color_hex(0xA6A39B), 0);
    lv_obj_align(cam_hint, LV_ALIGN_CENTER, 0, 48);

    /* Vision AI Scan Result Overlay Banner (bottom of viewport, tap to dismiss) */
    s_ui.cam_result_card = lv_obj_create(viewport);
    lv_obj_set_size(s_ui.cam_result_card, 420, 104);
    lv_obj_align(s_ui.cam_result_card, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(s_ui.cam_result_card, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_ui.cam_result_card, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_ui.cam_result_card, 14, 0);
    lv_obj_set_style_border_width(s_ui.cam_result_card, 2, 0);
    lv_obj_set_style_border_color(s_ui.cam_result_card, COL_ORANGE, 0);
    lv_obj_set_style_pad_all(s_ui.cam_result_card, 10, 0);
    lv_obj_remove_flag(s_ui.cam_result_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_ui.cam_result_card, on_dismiss_scan_result, LV_EVENT_CLICKED, NULL);

    s_ui.cam_result_sev_pill = lv_obj_create(s_ui.cam_result_card);
    lv_obj_set_size(s_ui.cam_result_sev_pill, 112, 24);
    lv_obj_align(s_ui.cam_result_sev_pill, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_radius(s_ui.cam_result_sev_pill, 12, 0);
    lv_obj_set_style_border_width(s_ui.cam_result_sev_pill, 0, 0);
    lv_obj_set_style_pad_all(s_ui.cam_result_sev_pill, 0, 0);
    lv_obj_remove_flag(s_ui.cam_result_sev_pill, LV_OBJ_FLAG_SCROLLABLE);
    s_ui.cam_result_sev_lbl = lv_label_create(s_ui.cam_result_sev_pill);
    lv_obj_set_style_text_font(s_ui.cam_result_sev_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(s_ui.cam_result_sev_lbl, "SCANNING");
    lv_obj_center(s_ui.cam_result_sev_lbl);

    lv_obj_t *dismiss_hint = lv_label_create(s_ui.cam_result_card);
    lv_label_set_text(dismiss_hint, "Tap to hide");
    lv_obj_set_style_text_font(dismiss_hint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(dismiss_hint, COL_MUTED, 0);
    lv_obj_align(dismiss_hint, LV_ALIGN_TOP_RIGHT, 0, 4);

    s_ui.cam_result_banner_lbl = lv_label_create(s_ui.cam_result_card);
    lv_obj_set_width(s_ui.cam_result_banner_lbl, 396);
    lv_obj_set_style_text_font(s_ui.cam_result_banner_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.cam_result_banner_lbl, COL_INK, 0);
    lv_label_set_long_mode(s_ui.cam_result_banner_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.cam_result_banner_lbl, "Scanning Malaysian Law...");
    lv_obj_align(s_ui.cam_result_banner_lbl, LV_ALIGN_TOP_LEFT, 0, 29);

    s_ui.cam_result_bylaw_lbl = lv_label_create(s_ui.cam_result_card);
    lv_obj_set_width(s_ui.cam_result_bylaw_lbl, 396);
    lv_obj_set_style_text_font(s_ui.cam_result_bylaw_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.cam_result_bylaw_lbl, COL_MUTED, 0);
    lv_label_set_long_mode(s_ui.cam_result_bylaw_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.cam_result_bylaw_lbl, "");
    lv_obj_align(s_ui.cam_result_bylaw_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* Bottom Action Bar (y=386..460) */
    lv_obj_t *back_btn = lv_button_create(s_ui.scr_camera);
    lv_obj_set_size(back_btn, 128, 70);
    lv_obj_set_pos(back_btn, 18, 388);
    style_btn_base(back_btn, COL_CARD, 16);
    lv_obj_set_style_border_width(back_btn, 1, 0);
    lv_obj_set_style_border_color(back_btn, COL_BORDER, 0);
    lv_obj_set_style_bg_color(back_btn, COL_CARD_ACTIVE, LV_STATE_PRESSED);
    lv_obj_add_event_cb(back_btn, on_back_to_main, LV_EVENT_CLICKED, NULL);
    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT "  Back");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(back_lbl, COL_INK, 0);
    lv_obj_center(back_lbl);

    s_ui.cam_snap_btn = lv_button_create(s_ui.scr_camera);
    lv_obj_set_size(s_ui.cam_snap_btn, 304, 70);
    lv_obj_set_pos(s_ui.cam_snap_btn, 158, 388);
    style_btn_base(s_ui.cam_snap_btn, COL_ORANGE, 16);
    lv_obj_set_style_bg_color(s_ui.cam_snap_btn, lv_color_hex(0xDF3E00), LV_STATE_PRESSED);
    lv_obj_add_event_cb(s_ui.cam_snap_btn, on_snap_scan, LV_EVENT_CLICKED, NULL);
    s_ui.cam_snap_lbl = lv_label_create(s_ui.cam_snap_btn);
    lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
    lv_obj_set_style_text_font(s_ui.cam_snap_lbl, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_ui.cam_snap_lbl, COL_WHITE, 0);
    lv_obj_center(s_ui.cam_snap_lbl);
}

/* ---------- Screen 3: Malaysian PBT Premises Checklist ---------- */

static void build_checklist_screen(void)
{
    s_ui.scr_checklist = lv_obj_create(NULL);
    style_screen(s_ui.scr_checklist);

    /* Top Bar (y=0..58) */
    lv_obj_t *back_btn = lv_button_create(s_ui.scr_checklist);
    lv_obj_set_size(back_btn, 92, 40);
    lv_obj_set_pos(back_btn, 18, 9);
    style_btn_base(back_btn, COL_CARD, 12);
    lv_obj_set_style_border_width(back_btn, 1, 0);
    lv_obj_set_style_border_color(back_btn, COL_BORDER, 0);
    lv_obj_add_event_cb(back_btn, on_back_to_main, LV_EVENT_CLICKED, NULL);
    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(back_lbl, COL_INK, 0);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(s_ui.scr_checklist);
    lv_label_set_text(title, "PBT Checklist");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 17);

    lv_obj_t *sum_pill = lv_obj_create(s_ui.scr_checklist);
    lv_obj_set_size(sum_pill, 96, 34);
    lv_obj_set_pos(sum_pill, 366, 12);
    style_card(sum_pill, 17);
    lv_obj_set_style_pad_all(sum_pill, 0, 0);
    s_ui.chk_summary_lbl = lv_label_create(sum_pill);
    lv_obj_set_style_text_font(s_ui.chk_summary_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.chk_summary_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.chk_summary_lbl, "0/6 Done");
    lv_obj_center(s_ui.chk_summary_lbl);

    create_header_divider(s_ui.scr_checklist, 58);

    /* Scrollable list container holding all 6 PBT items cleanly */
    lv_obj_t *list = lv_obj_create(s_ui.scr_checklist);
    lv_obj_set_size(list, 480, 416);
    lv_obj_set_pos(list, 0, 62);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_hor(list, 18, 0);
    lv_obj_set_style_pad_ver(list, 8, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        lv_obj_t *row = lv_button_create(list);
        lv_obj_set_size(row, 444, 58);
        style_btn_base(row, COL_CARD, 14);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, COL_BORDER, 0);
        lv_obj_set_style_bg_color(row, COL_CARD_ACTIVE, LV_STATE_PRESSED);
        lv_obj_add_event_cb(row, on_checklist_item_tap, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_ui.chk_row_card[i] = row;

        /* Index Badge */
        lv_obj_t *num_badge = lv_obj_create(row);
        lv_obj_set_size(num_badge, 30, 30);
        lv_obj_align(num_badge, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_set_style_radius(num_badge, 15, 0);
        lv_obj_set_style_bg_color(num_badge, COL_WHITE, 0);
        lv_obj_set_style_border_width(num_badge, 1, 0);
        lv_obj_set_style_border_color(num_badge, COL_BORDER, 0);
        lv_obj_set_style_pad_all(num_badge, 0, 0);
        lv_obj_remove_flag(num_badge, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(num_badge, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *num_lbl = lv_label_create(num_badge);
        char idx_str[4];
        snprintf(idx_str, sizeof(idx_str), "%d", i + 1);
        lv_label_set_text(num_lbl, idx_str);
        lv_obj_set_style_text_font(num_lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(num_lbl, COL_INK, 0);
        lv_obj_center(num_lbl);

        /* Item Label */
        lv_obj_t *lbl = lv_label_create(row);
        lv_label_set_text(lbl, RONDA_CHECKLIST_META[i].label);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(lbl, COL_INK, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 56, 0);

        /* Status Pill */
        lv_obj_t *pill = lv_obj_create(row);
        lv_obj_set_size(pill, 118, 34);
        lv_obj_align(pill, LV_ALIGN_RIGHT_MID, -12, 0);
        lv_obj_set_style_radius(pill, 17, 0);
        lv_obj_set_style_border_width(pill, 0, 0);
        lv_obj_set_style_pad_all(pill, 0, 0);
        lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(pill, LV_OBJ_FLAG_CLICKABLE);
        s_ui.chk_row_pill[i] = pill;

        lv_obj_t *pill_lbl = lv_label_create(pill);
        lv_obj_set_style_text_font(pill_lbl, &lv_font_montserrat_14, 0);
        lv_label_set_text(pill_lbl, "OPEN");
        lv_obj_center(pill_lbl);
        s_ui.chk_row_pill_lbl[i] = pill_lbl;
    }
}

/* ---------- Screen 4: Settings (Physical AI Button Toggle) ---------- */

static void build_settings_screen(void)
{
    s_ui.scr_settings = lv_obj_create(NULL);
    style_screen(s_ui.scr_settings);

    /* Top Bar (y=0..54) */
    lv_obj_t *back_btn = lv_button_create(s_ui.scr_settings);
    lv_obj_set_size(back_btn, 92, 38);
    lv_obj_set_pos(back_btn, 18, 8);
    style_btn_base(back_btn, COL_CARD, 12);
    lv_obj_set_style_border_width(back_btn, 1, 0);
    lv_obj_set_style_border_color(back_btn, COL_BORDER, 0);
    lv_obj_add_event_cb(back_btn, on_back_to_main, LV_EVENT_CLICKED, NULL);
    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(back_lbl, COL_INK, 0);
    lv_obj_center(back_lbl);

    lv_obj_t *title = lv_label_create(s_ui.scr_settings);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 15);

    lv_obj_t *ai_chip = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(ai_chip, 84, 30);
    lv_obj_set_pos(ai_chip, 378, 12);
    lv_obj_set_style_bg_color(ai_chip, COL_ORANGE_SOFT, 0);
    lv_obj_set_style_radius(ai_chip, 15, 0);
    lv_obj_set_style_border_width(ai_chip, 0, 0);
    lv_obj_set_style_pad_all(ai_chip, 0, 0);
    lv_obj_remove_flag(ai_chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *ai_chip_lbl = lv_label_create(ai_chip);
    lv_label_set_text(ai_chip_lbl, "AI BTN");
    lv_obj_set_style_text_font(ai_chip_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ai_chip_lbl, COL_ORANGE, 0);
    lv_obj_center(ai_chip_lbl);

    create_header_divider(s_ui.scr_settings, 54);

    /* Card 1: Wi-Fi (y=62..144) */
    lv_obj_t *wifi_card = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(wifi_card, 444, 82);
    lv_obj_set_pos(wifi_card, 18, 62);
    style_card(wifi_card, 14);
    lv_obj_set_style_pad_hor(wifi_card, 14, 0);
    lv_obj_set_style_pad_ver(wifi_card, 10, 0);

    s_ui.set_wifi_ssid_lbl = lv_label_create(wifi_card);
    lv_obj_set_width(s_ui.set_wifi_ssid_lbl, 290);
    lv_label_set_long_mode(s_ui.set_wifi_ssid_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_ui.set_wifi_ssid_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.set_wifi_ssid_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.set_wifi_ssid_lbl, LV_SYMBOL_WIFI "  Wi-Fi: ...");
    lv_obj_align(s_ui.set_wifi_ssid_lbl, LV_ALIGN_TOP_LEFT, 0, 0);

    s_ui.set_wifi_badge = lv_obj_create(wifi_card);
    lv_obj_set_size(s_ui.set_wifi_badge, 106, 24);
    lv_obj_align(s_ui.set_wifi_badge, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_radius(s_ui.set_wifi_badge, 12, 0);
    lv_obj_set_style_border_width(s_ui.set_wifi_badge, 0, 0);
    lv_obj_set_style_pad_all(s_ui.set_wifi_badge, 0, 0);
    lv_obj_remove_flag(s_ui.set_wifi_badge, LV_OBJ_FLAG_SCROLLABLE);
    s_ui.set_wifi_badge_lbl = lv_label_create(s_ui.set_wifi_badge);
    lv_obj_set_style_text_font(s_ui.set_wifi_badge_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(s_ui.set_wifi_badge_lbl, "OFFLINE");
    lv_obj_center(s_ui.set_wifi_badge_lbl);

    s_ui.set_wifi_ip_lbl = lv_label_create(wifi_card);
    lv_obj_set_style_text_font(s_ui.set_wifi_ip_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_wifi_ip_lbl, COL_MUTED, 0);
    lv_label_set_text(s_ui.set_wifi_ip_lbl, "IP: Not Connected");
    lv_obj_align(s_ui.set_wifi_ip_lbl, LV_ALIGN_BOTTOM_LEFT, 0, -4);

    lv_obj_t *reconn_btn = lv_button_create(wifi_card);
    lv_obj_set_size(reconn_btn, 162, 34);
    lv_obj_align(reconn_btn, LV_ALIGN_BOTTOM_RIGHT, 0, 2);
    style_btn_base(reconn_btn, COL_ORANGE, 10);
    lv_obj_add_event_cb(reconn_btn, on_wifi_reconnect_btn, LV_EVENT_CLICKED, NULL);
    lv_obj_t *reconn_lbl = lv_label_create(reconn_btn);
    lv_label_set_text(reconn_lbl, LV_SYMBOL_REFRESH " Reconnect Wi-Fi");
    lv_obj_set_style_text_font(reconn_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(reconn_lbl, COL_WHITE, 0);
    lv_obj_center(reconn_lbl);

    /* Card 2: Hardware Speaker Volume (y=152..216) */
    lv_obj_t *vol_card = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(vol_card, 444, 64);
    lv_obj_set_pos(vol_card, 18, 152);
    style_card(vol_card, 14);
    lv_obj_set_style_pad_hor(vol_card, 14, 0);
    lv_obj_set_style_pad_ver(vol_card, 8, 0);

    lv_obj_t *vol_title = lv_label_create(vol_card);
    lv_label_set_text(vol_title, LV_SYMBOL_VOLUME_MAX "  Speaker Volume");
    lv_obj_set_style_text_font(vol_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(vol_title, COL_INK, 0);
    lv_obj_align(vol_title, LV_ALIGN_LEFT_MID, 0, 0);

    s_ui.set_vol_lbl = lv_label_create(vol_card);
    lv_label_set_text(s_ui.set_vol_lbl, "70%");
    lv_obj_set_style_text_font(s_ui.set_vol_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.set_vol_lbl, COL_ORANGE, 0);
    lv_obj_align(s_ui.set_vol_lbl, LV_ALIGN_RIGHT_MID, -130, 0);

    lv_obj_t *vol_minus = lv_button_create(vol_card);
    lv_obj_set_size(vol_minus, 52, 42);
    lv_obj_align(vol_minus, LV_ALIGN_RIGHT_MID, -62, 0);
    style_btn_base(vol_minus, COL_WHITE, 12);
    lv_obj_set_style_border_width(vol_minus, 1, 0);
    lv_obj_set_style_border_color(vol_minus, COL_BORDER, 0);
    lv_obj_add_event_cb(vol_minus, on_vol_minus, LV_EVENT_CLICKED, NULL);
    lv_obj_t *minus_lbl = lv_label_create(vol_minus);
    lv_label_set_text(minus_lbl, "-");
    lv_obj_set_style_text_font(minus_lbl, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(minus_lbl, COL_INK, 0);
    lv_obj_center(minus_lbl);

    lv_obj_t *vol_plus = lv_button_create(vol_card);
    lv_obj_set_size(vol_plus, 52, 42);
    lv_obj_align(vol_plus, LV_ALIGN_RIGHT_MID, 0, 0);
    style_btn_base(vol_plus, COL_ORANGE, 12);
    lv_obj_add_event_cb(vol_plus, on_vol_plus, LV_EVENT_CLICKED, NULL);
    lv_obj_t *plus_lbl = lv_label_create(vol_plus);
    lv_label_set_text(plus_lbl, "+");
    lv_obj_set_style_text_font(plus_lbl, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(plus_lbl, COL_WHITE, 0);
    lv_obj_center(plus_lbl);

    /* Card 3: Owner Readout Language (y=224..312) */
    lv_obj_t *lang_card = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(lang_card, 444, 88);
    lv_obj_set_pos(lang_card, 18, 224);
    style_card(lang_card, 14);
    lv_obj_set_style_pad_hor(lang_card, 14, 0);
    lv_obj_set_style_pad_ver(lang_card, 10, 0);

    lv_obj_t *lang_hdr = lv_label_create(lang_card);
    lv_label_set_text(lang_hdr, "Owner Language");
    lv_obj_set_style_text_font(lang_hdr, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lang_hdr, COL_INK, 0);
    lv_obj_align(lang_hdr, LV_ALIGN_TOP_LEFT, 0, 0);

    s_ui.set_lang_name_lbl = lv_label_create(lang_card);
    lv_label_set_text(s_ui.set_lang_name_lbl, "English (EN)");
    lv_obj_set_style_text_font(s_ui.set_lang_name_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_lang_name_lbl, COL_ORANGE, 0);
    lv_obj_align(s_ui.set_lang_name_lbl, LV_ALIGN_TOP_RIGHT, 0, 2);

    for (uint8_t i = 0; i < RONDA_LANG_COUNT; ++i) {
        lv_obj_t *btn = lv_button_create(lang_card);
        lv_obj_set_size(btn, 96, 36);
        lv_obj_set_pos(btn, i * 106, 30);
        style_btn_base(btn, COL_WHITE, 10);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_border_color(btn, COL_BORDER, 0);
        lv_obj_add_event_cb(btn, on_lang_select, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        s_ui.set_lang_btn[i] = btn;

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, RONDA_LANG_META[i].code);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, 0);
        lv_obj_center(lbl);
        s_ui.set_lang_btn_lbl[i] = lbl;
    }

    /* Card 4: Device About (y=320..436) */
    lv_obj_t *about_card = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(about_card, 444, 116);
    lv_obj_set_pos(about_card, 18, 320);
    style_card(about_card, 14);
    lv_obj_set_style_pad_hor(about_card, 14, 0);
    lv_obj_set_style_pad_ver(about_card, 10, 0);

    lv_obj_t *ab_hdr = lv_label_create(about_card);
    lv_label_set_text(ab_hdr, RONDA_HARDWARE_LABEL "  |  " RONDA_FIRMWARE_LABEL);
    lv_obj_set_style_text_font(ab_hdr, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ab_hdr, COL_INK, 0);
    lv_obj_set_pos(ab_hdr, 0, 0);

    s_ui.set_about_mac_lbl = lv_label_create(about_card);
    lv_label_set_text(s_ui.set_about_mac_lbl, "MAC: 00:00:00:00:00:00");
    lv_obj_set_style_text_font(s_ui.set_about_mac_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_about_mac_lbl, COL_MUTED, 0);
    lv_obj_set_pos(s_ui.set_about_mac_lbl, 0, 26);

    s_ui.set_about_ip_lbl = lv_label_create(about_card);
    lv_label_set_text(s_ui.set_about_ip_lbl, "IP: Not Connected   |   Srv: " RONDA_SERVER_HOST_DISPLAY);
    lv_obj_set_width(s_ui.set_about_ip_lbl, 414);
    lv_label_set_long_mode(s_ui.set_about_ip_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_ui.set_about_ip_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_about_ip_lbl, COL_MUTED, 0);
    lv_obj_set_pos(s_ui.set_about_ip_lbl, 0, 50);

    lv_obj_t *ab_agora = lv_label_create(about_card);
    lv_label_set_text(ab_agora, "Agora Channel: " RONDA_AGORA_CHANNEL);
    lv_obj_set_style_text_font(ab_agora, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ab_agora, COL_INK, 0);
    lv_obj_set_pos(ab_agora, 0, 74);

    /* Footer Hint */
    lv_obj_t *footer = lv_label_create(s_ui.scr_settings);
    lv_label_set_text(footer, "Press AI Button to return to Menu");
    lv_obj_set_style_text_font(footer, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(footer, COL_MUTED, 0);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -14);
}

/* ---------- Live State Synchronization to Widgets ---------- */

static void refresh_all_ui_locked(void)
{
    ronda_state_t st;
    ronda_state_get(&st);

    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];
    s_syncing_widgets = true;

    /* 1. Main Menu */
    if (st.wifi_connected) {
        lv_obj_set_style_bg_color(s_ui.main_wifi_pill, COL_GREEN_SOFT, 0);
        lv_obj_set_style_border_color(s_ui.main_wifi_pill, COL_GREEN, 0);
        lv_obj_set_style_text_color(s_ui.main_wifi_lbl, COL_GREEN, 0);
        lv_label_set_text(s_ui.main_wifi_lbl, LV_SYMBOL_WIFI " WIFI OK");
    } else if (st.wifi_connecting) {
        lv_obj_set_style_bg_color(s_ui.main_wifi_pill, COL_ORANGE_SOFT, 0);
        lv_obj_set_style_border_color(s_ui.main_wifi_pill, COL_ORANGE, 0);
        lv_obj_set_style_text_color(s_ui.main_wifi_lbl, COL_ORANGE, 0);
        lv_label_set_text(s_ui.main_wifi_lbl, "JOINING...");
    } else {
        lv_obj_set_style_bg_color(s_ui.main_wifi_pill, COL_CARD, 0);
        lv_obj_set_style_border_color(s_ui.main_wifi_pill, COL_BORDER, 0);
        lv_obj_set_style_text_color(s_ui.main_wifi_lbl, COL_MUTED, 0);
        lv_label_set_text(s_ui.main_wifi_lbl, "OFFLINE");
    }

    lv_label_set_text(s_ui.main_lang_lbl, lang->code);

    if (st.ai_online) {
        lv_obj_set_style_bg_color(s_ui.main_agora_badge, COL_ORANGE, 0);
        lv_obj_set_style_text_color(s_ui.main_agora_badge_lbl, COL_WHITE, 0);
        lv_label_set_text(s_ui.main_agora_badge_lbl, "AGORA AI: LIVE");
        lv_obj_add_state(s_ui.main_ai_switch, LV_STATE_CHECKED);
    } else {
        lv_obj_set_style_bg_color(s_ui.main_agora_badge, COL_WHITE, 0);
        lv_obj_set_style_text_color(s_ui.main_agora_badge_lbl, COL_MUTED, 0);
        lv_label_set_text(s_ui.main_agora_badge_lbl, "AGORA AI: STANDBY");
        lv_obj_remove_state(s_ui.main_ai_switch, LV_STATE_CHECKED);
    }

    lv_label_set_text(s_ui.main_server_lbl,
                      st.server_reachable ? "SYNCED LIVE" : (st.wifi_connected ? "LAN READY" : "LOCAL MODE"));
    lv_label_set_text(s_ui.main_banner_lbl, st.banner);
    lv_label_set_text(s_ui.main_subtext_lbl, st.subtext);

    int pass_cnt = 0, viol_cnt = 0;
    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        if (st.checklist[i] == RONDA_CHK_PASS) pass_cnt++;
        else if (st.checklist[i] == RONDA_CHK_VIOLATION) viol_cnt++;
    }
    char chk_sub[40];
    snprintf(chk_sub, sizeof(chk_sub), "%d Pass  |  %d Viol", pass_cnt, viol_cnt);
    lv_label_set_text(s_ui.main_chk_sub_lbl, chk_sub);

    char read_sub[48];
    snprintf(read_sub, sizeof(read_sub), "Speak in %s", lang->name);
    lv_label_set_text(s_ui.main_readout_sub_lbl, read_sub);

    /* 2. Camera Screen */
    if (st.scan_in_progress) {
        lv_obj_set_style_bg_color(s_ui.cam_status_pill, COL_ORANGE, 0);
        lv_obj_set_style_text_color(s_ui.cam_status_lbl, COL_WHITE, 0);
        lv_label_set_text(s_ui.cam_status_lbl, "SCANNING...");
        lv_label_set_text(s_ui.cam_snap_lbl, "SCANNING...");
    } else if (st.camera_ready) {
        lv_obj_set_style_bg_color(s_ui.cam_status_pill, COL_GREEN_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.cam_status_lbl, COL_GREEN, 0);
        lv_label_set_text(s_ui.cam_status_lbl, "LIVE H2");
        lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
    } else {
        lv_obj_set_style_bg_color(s_ui.cam_status_pill, COL_ORANGE_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.cam_status_lbl, COL_ORANGE, 0);
        lv_label_set_text(s_ui.cam_status_lbl, "NO CAMERA");
        lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
    }

    lv_label_set_text(s_ui.cam_stream_lbl, st.wifi_connected ? "STREAM ON" : "NO WIFI");

    if (st.camera_ready) {
        lv_obj_add_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(s_ui.cam_no_hw_lbl, st.camera_status);
        lv_obj_remove_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_HIDDEN);
    }

    if (st.scan_result_visible) {
        lv_obj_remove_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_ui.cam_result_card);
        lv_label_set_text(s_ui.cam_result_sev_lbl, st.scan_severity);
        lv_label_set_text(s_ui.cam_result_banner_lbl, st.scan_banner);
        lv_label_set_text(s_ui.cam_result_bylaw_lbl, st.scan_bylaw);

        if (strcasecmp(st.scan_severity, "COMPLIANT") == 0 ||
            strcasecmp(st.scan_severity, "PASS") == 0 ||
            strcasecmp(st.scan_severity, "VERIFIED") == 0 ||
            strcasecmp(st.scan_severity, "LOW") == 0) {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_GREEN, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_WHITE, 0);
            lv_obj_set_style_border_color(s_ui.cam_result_card, COL_GREEN, 0);
        } else if (strcasecmp(st.scan_severity, "CRITICAL") == 0 ||
                   strcasecmp(st.scan_severity, "HIGH") == 0 ||
                   strcasecmp(st.scan_severity, "VIOLATION") == 0 ||
                   strcasecmp(st.scan_severity, "ERROR") == 0) {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_RED, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_WHITE, 0);
            lv_obj_set_style_border_color(s_ui.cam_result_card, COL_RED, 0);
        } else {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_ORANGE, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_WHITE, 0);
            lv_obj_set_style_border_color(s_ui.cam_result_card, COL_ORANGE, 0);
        }
    } else {
        lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
    }

    /* 3. Checklist Screen */
    char sum_buf[24];
    snprintf(sum_buf, sizeof(sum_buf), "%d/%d Done", pass_cnt + viol_cnt, RONDA_CHECKLIST_COUNT);
    lv_label_set_text(s_ui.chk_summary_lbl, sum_buf);

    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        ronda_chk_status_t cst = st.checklist[i];
        if (cst == RONDA_CHK_PASS) {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_GREEN, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_WHITE, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], LV_SYMBOL_OK " PASS");
            lv_obj_set_style_border_color(s_ui.chk_row_card[i], COL_GREEN, 0);
        } else if (cst == RONDA_CHK_VIOLATION) {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_ORANGE, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_WHITE, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], "VIOLATION");
            lv_obj_set_style_border_color(s_ui.chk_row_card[i], COL_ORANGE, 0);
        } else {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_WHITE, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_MUTED, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], "OPEN");
            lv_obj_set_style_border_color(s_ui.chk_row_card[i], COL_BORDER, 0);
        }
    }

    /* 4. Settings Screen */
    char ssid_line[64];
    snprintf(ssid_line, sizeof(ssid_line), LV_SYMBOL_WIFI "  %s", st.wifi_ssid);
    lv_label_set_text(s_ui.set_wifi_ssid_lbl, ssid_line);

    char ip_line[48];
    snprintf(ip_line, sizeof(ip_line), "IP: %s", st.wifi_ip);
    lv_label_set_text(s_ui.set_wifi_ip_lbl, ip_line);

    if (st.wifi_connected) {
        lv_obj_set_style_bg_color(s_ui.set_wifi_badge, COL_GREEN_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.set_wifi_badge_lbl, COL_GREEN, 0);
        lv_label_set_text(s_ui.set_wifi_badge_lbl, "CONNECTED");
    } else if (st.wifi_connecting) {
        lv_obj_set_style_bg_color(s_ui.set_wifi_badge, COL_ORANGE_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.set_wifi_badge_lbl, COL_ORANGE, 0);
        lv_label_set_text(s_ui.set_wifi_badge_lbl, "CONNECTING");
    } else {
        lv_obj_set_style_bg_color(s_ui.set_wifi_badge, COL_WHITE, 0);
        lv_obj_set_style_text_color(s_ui.set_wifi_badge_lbl, COL_MUTED, 0);
        lv_label_set_text(s_ui.set_wifi_badge_lbl, "OFFLINE");
    }

    char vol_str[16];
    snprintf(vol_str, sizeof(vol_str), "%u%%", (unsigned)st.volume);
    lv_label_set_text(s_ui.set_vol_lbl, vol_str);

    lv_label_set_text(s_ui.set_lang_name_lbl, lang->display);
    for (uint8_t i = 0; i < RONDA_LANG_COUNT; ++i) {
        if (i == st.lang_idx) {
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_ORANGE, 0);
            lv_obj_set_style_border_color(s_ui.set_lang_btn[i], COL_ORANGE, 0);
            lv_obj_set_style_text_color(s_ui.set_lang_btn_lbl[i], COL_WHITE, 0);
        } else {
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_WHITE, 0);
            lv_obj_set_style_border_color(s_ui.set_lang_btn[i], COL_BORDER, 0);
            lv_obj_set_style_text_color(s_ui.set_lang_btn_lbl[i], COL_INK, 0);
        }
    }

    char mac_line[48];
    snprintf(mac_line, sizeof(mac_line), "MAC: %s", st.mac_str);
    lv_label_set_text(s_ui.set_about_mac_lbl, mac_line);

    char about_ip[96];
    snprintf(about_ip, sizeof(about_ip), "IP: %s  |  Srv: %s", st.wifi_ip, RONDA_SERVER_HOST_DISPLAY);
    lv_label_set_text(s_ui.set_about_ip_lbl, about_ip);

    s_syncing_widgets = false;
}

/* ---------- Async LVGL Dispatchers ---------- */

static void refresh_async_cb(void *arg)
{
    (void)arg;
    s_refresh_pending = false;
    refresh_all_ui_locked();
}

static void cam_frame_async_cb(void *arg)
{
    (void)arg;
    s_cam_frame_pending = false;
    if (!s_ui.cam_canvas || ronda_state_get_screen() != RONDA_SCREEN_CAMERA) {
        return;
    }
    lv_draw_buf_t *draw_buf = lv_canvas_get_draw_buf(s_ui.cam_canvas);
    if (draw_buf) {
        lv_draw_buf_invalidate_cache(draw_buf, NULL);
        lv_image_cache_drop(draw_buf);
    }
    lv_obj_invalidate(s_ui.cam_canvas);
}

static void toggle_settings_async_cb(void *arg)
{
    (void)arg;
    ronda_screen_t cur = ronda_state_get_screen();
    if (cur == RONDA_SCREEN_SETTINGS) {
        ESP_LOGI(TAG, "AI button: Settings -> Main Menu");
        switch_to_screen_locked(RONDA_SCREEN_MAIN);
    } else {
        ESP_LOGI(TAG, "AI button: Screen %d -> Settings", (int)cur);
        switch_to_screen_locked(RONDA_SCREEN_SETTINGS);
    }
}

/* ---------- Public API ---------- */

esp_err_t ronda_ui_init(lv_display_t *display, uint16_t *cam_buf, int cam_w, int cam_h)
{
    if (!display || !cam_buf || cam_w <= 0 || cam_h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.cam_buf = cam_buf;
    s_ui.cam_w = cam_w;
    s_ui.cam_h = cam_h;

    if (!bsp_display_lock(-1)) {
        ESP_LOGE(TAG, "Acquire LVGL lock failed");
        return ESP_ERR_INVALID_STATE;
    }

    build_main_screen();
    build_camera_screen();
    build_checklist_screen();
    build_settings_screen();
    refresh_all_ui_locked();
    lv_screen_load(s_ui.scr_main);

    bsp_display_unlock();
    ESP_LOGI(TAG, "RondaAI 4-screen LVGL UI ready (480x480)");
    return ESP_OK;
}

void ronda_ui_request_refresh(void)
{
    if (!s_ui.scr_main || s_refresh_pending) {
        return;
    }
    s_refresh_pending = true;
    if (lv_async_call(refresh_async_cb, NULL) != LV_RESULT_OK) {
        s_refresh_pending = false;
    }
}

void ronda_ui_notify_camera_frame(void)
{
    if (!s_ui.cam_canvas || s_cam_frame_pending) {
        return;
    }
    s_cam_frame_pending = true;
    if (lv_async_call(cam_frame_async_cb, NULL) != LV_RESULT_OK) {
        s_cam_frame_pending = false;
    }
}

void ronda_ui_toggle_settings_from_button(void)
{
    if (!s_ui.scr_main) {
        return;
    }
    ronda_haptic_pulse(25, 70);
    (void)lv_async_call(toggle_settings_async_cb, NULL);
}
