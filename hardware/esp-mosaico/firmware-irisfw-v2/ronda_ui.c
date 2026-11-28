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

/*
 * Impeccable Swiss Industrial Palette (480x480 CO5300 AMOLED)
 * Shared token system with RondaAI web console:
 * - Warm Alabaster canvas (#F6F4EE)
 * - Pure White grounded cards (#FFFFFF) with single elevation: 1px #E3DFD7 border, NO shadow
 * - Floating camera overlay sheet: shadow only, NO border (elevation declared once)
 * - Charcoal ink (#141413), Muted warm stone (#6B6862, >= 5.0:1 contrast)
 * - International Orange (#FF4C01 / pressed #D93E00) strictly for primary actions & active states
 */
#define COL_BG             lv_color_hex(0xF6F4EE)
#define COL_SURFACE        lv_color_hex(0xFFFFFF)
#define COL_SURFACE_ALT    lv_color_hex(0xF3F1EC)
#define COL_SURFACE_PILL   lv_color_hex(0xEBE8E0)
#define COL_SURFACE_PRESS  lv_color_hex(0xE8E4DC)
#define COL_BORDER         lv_color_hex(0xE3DFD7)
#define COL_BORDER_PRESS   lv_color_hex(0xCFCAC0)
#define COL_DIVIDER        lv_color_hex(0xECE9E2)

#define COL_INK            lv_color_hex(0x141413)
#define COL_MUTED          lv_color_hex(0x6B6862)
#define COL_DOT_IDLE       lv_color_hex(0x9C9890)
#define COL_WHITE          lv_color_hex(0xFFFFFF)

#define COL_ORANGE         lv_color_hex(0xFF4C01)
#define COL_ORANGE_PRESS   lv_color_hex(0xD93E00)
#define COL_ORANGE_INK     lv_color_hex(0xC73700)
#define COL_ORANGE_SOFT    lv_color_hex(0xFFF1EB)

#define COL_EMERALD        lv_color_hex(0x059669)
#define COL_EMERALD_SOFT   lv_color_hex(0xECFDF5)

#define COL_AMBER          lv_color_hex(0xD97706)
#define COL_AMBER_SOFT     lv_color_hex(0xFFFBEB)

#define COL_ROSE           lv_color_hex(0xE11D48)
#define COL_ROSE_SOFT      lv_color_hex(0xFFF1F2)

#define COL_VIEW_BG        lv_color_hex(0x141413)
#define COL_VIEW_SURFACE   lv_color_hex(0x232220)
#define COL_VIEW_BORDER    lv_color_hex(0x2E2C29)
#define COL_VIEW_MUTED     lv_color_hex(0xA8A49C)

/* U+2022 Bullet (included in LVGL built-in Montserrat glyph set) */
#define BULLET_UTF8        "\xE2\x80\xA2"

typedef struct {
    lv_obj_t *scr_main;
    lv_obj_t *scr_camera;
    lv_obj_t *scr_checklist;
    lv_obj_t *scr_settings;

    /* Screen 1: Main Menu */
    lv_obj_t *main_wifi_pill;
    lv_obj_t *main_wifi_dot;
    lv_obj_t *main_wifi_lbl;
    lv_obj_t *main_agora_dot;
    lv_obj_t *main_agora_lbl;
    lv_obj_t *main_lang_lbl;
    lv_obj_t *main_banner_lbl;
    lv_obj_t *main_subtext_lbl;
    lv_obj_t *main_ai_switch;
    lv_obj_t *main_chk_pill;
    lv_obj_t *main_chk_pill_lbl;
    lv_obj_t *main_chk_meta_lbl;
    lv_obj_t *main_readout_lang_lbl;

    /* Screen 2: Camera Viewfinder */
    lv_obj_t *cam_status_pill;
    lv_obj_t *cam_status_dot;
    lv_obj_t *cam_status_lbl;
    lv_obj_t *cam_stream_dot;
    lv_obj_t *cam_stream_lbl;
    lv_obj_t *cam_canvas;
    lv_obj_t *cam_no_hw_panel;
    lv_obj_t *cam_no_hw_lbl;
    lv_obj_t *cam_result_card;
    lv_obj_t *cam_result_sev_pill;
    lv_obj_t *cam_result_sev_lbl;
    lv_obj_t *cam_result_done_btn;
    lv_obj_t *cam_result_banner_lbl;
    lv_obj_t *cam_result_bylaw_lbl;
    lv_obj_t *cam_footer_title_lbl;
    lv_obj_t *cam_footer_sub_lbl;
    lv_obj_t *cam_snap_btn;
    lv_obj_t *cam_snap_lbl;

    /* Screen 3: Checklist */
    lv_obj_t *chk_summary_pill;
    lv_obj_t *chk_summary_lbl;
    lv_obj_t *chk_row_pill[RONDA_CHECKLIST_COUNT];
    lv_obj_t *chk_row_pill_lbl[RONDA_CHECKLIST_COUNT];

    /* Screen 4: Settings */
    lv_obj_t *set_scroll;
    lv_obj_t *set_wifi_ssid_lbl;
    lv_obj_t *set_wifi_ip_lbl;
    lv_obj_t *set_wifi_badge;
    lv_obj_t *set_wifi_badge_dot;
    lv_obj_t *set_wifi_badge_lbl;
    lv_obj_t *set_ap_banner;
    lv_obj_t *set_ap_btn;
    lv_obj_t *set_ap_btn_lbl;
    lv_obj_t *set_vol_lbl;
    lv_obj_t *set_vol_bar;
    lv_obj_t *set_vol_minus_lbl;
    lv_obj_t *set_vol_plus_lbl;
    lv_obj_t *set_lang_name_lbl;
    lv_obj_t *set_lang_btn[RONDA_LANG_COUNT];
    lv_obj_t *set_lang_btn_lbl[RONDA_LANG_COUNT];
    lv_obj_t *set_about_mac_lbl;
    lv_obj_t *set_about_url_lbl;

    uint16_t *cam_buf;
    int cam_w;
    int cam_h;
} ronda_ui_t;

static ronda_ui_t s_ui;
static volatile bool s_refresh_pending;
static volatile bool s_cam_frame_pending;
static bool s_syncing_widgets;

/* ---------- Swiss Industrial Styling Primitives ---------- */

static void style_screen(lv_obj_t *scr)
{
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
}

static void style_transparent_row(lv_obj_t *obj, lv_flex_align_t main_align, int col_gap)
{
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_column(obj, col_gap, 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, main_align, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
}

/* Grounded white surface: elevation declared ONCE via crisp 1px warm stone border (zero shadow) */
static void style_card(lv_obj_t *obj, int radius)
{
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(obj, COL_SURFACE, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, COL_BORDER, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, radius, 0);
}

static void style_card_interactive(lv_obj_t *btn, int radius)
{
    style_card(btn, radius);
    lv_obj_set_style_bg_color(btn, COL_SURFACE_PRESS, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, COL_BORDER_PRESS, LV_STATE_PRESSED);
}

/* Solid primary action: zero border, zero halo shadow */
static void style_btn_primary(lv_obj_t *btn, int radius)
{
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(btn, COL_ORANGE, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, COL_ORANGE_PRESS, LV_STATE_PRESSED);
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_outline_width(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
}

/* Flat borderless control used INSIDE grounded white cards (prevents nested-card borders) */
static void style_btn_inset(lv_obj_t *btn, int radius)
{
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(btn, COL_SURFACE_ALT, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, COL_SURFACE_PRESS, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_outline_width(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
}

static lv_obj_t *create_dot(lv_obj_t *parent, int size, lv_color_t color)
{
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_set_size(dot, size, size);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, color, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_set_style_outline_width(dot, 0, 0);
    lv_obj_set_style_shadow_width(dot, 0, 0);
    lv_obj_set_style_pad_all(dot, 0, 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    return dot;
}

static lv_obj_t *create_hairline(lv_obj_t *parent, int width)
{
    lv_obj_t *line = lv_obj_create(parent);
    lv_obj_set_size(line, width, 1);
    lv_obj_set_style_bg_color(line, COL_DIVIDER, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_radius(line, 0, 0);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
    return line;
}

static lv_obj_t *create_back_pill(lv_obj_t *parent, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, 88, 38);
    style_card_interactive(btn, 12);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_ext_click_area(btn, 8);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lbl, COL_INK, 0);
    lv_obj_center(lbl);
    return btn;
}

/* Flat semantic status pill (no nested borders) */
static void create_status_pill(lv_obj_t *parent, int height,
                               lv_obj_t **pill_out, lv_obj_t **dot_out, lv_obj_t **lbl_out)
{
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, height);
    lv_obj_set_style_radius(pill, height / 2, 0);
    lv_obj_set_style_bg_color(pill, COL_SURFACE_PILL, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(pill, 0, 0);
    lv_obj_set_style_outline_width(pill, 0, 0);
    lv_obj_set_style_shadow_width(pill, 0, 0);
    lv_obj_set_style_pad_hor(pill, 11, 0);
    lv_obj_set_style_pad_ver(pill, 0, 0);
    lv_obj_set_style_pad_column(pill, 6, 0);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dot = create_dot(pill, 7, COL_DOT_IDLE);
    lv_obj_t *lbl = lv_label_create(pill);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl, COL_MUTED, 0);
    lv_label_set_text(lbl, "OFFLINE");

    *pill_out = pill;
    *dot_out = dot;
    *lbl_out = lbl;
}

static void add_viewfinder_corner(lv_obj_t *viewport, lv_align_t align, int x_ofs, int y_ofs)
{
    const int arm = 18;
    const int thick = 2;

    lv_obj_t *h_bar = lv_obj_create(viewport);
    lv_obj_set_size(h_bar, arm, thick);
    lv_obj_align(h_bar, align, x_ofs, y_ofs);
    lv_obj_set_style_bg_color(h_bar, COL_ORANGE, 0);
    lv_obj_set_style_bg_opa(h_bar, LV_OPA_80, 0);
    lv_obj_set_style_border_width(h_bar, 0, 0);
    lv_obj_set_style_radius(h_bar, 1, 0);
    lv_obj_set_style_pad_all(h_bar, 0, 0);
    lv_obj_remove_flag(h_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(h_bar, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *v_bar = lv_obj_create(viewport);
    lv_obj_set_size(v_bar, thick, arm);
    lv_obj_align(v_bar, align, x_ofs, y_ofs);
    lv_obj_set_style_bg_color(v_bar, COL_ORANGE, 0);
    lv_obj_set_style_bg_opa(v_bar, LV_OPA_80, 0);
    lv_obj_set_style_border_width(v_bar, 0, 0);
    lv_obj_set_style_radius(v_bar, 1, 0);
    lv_obj_set_style_pad_all(v_bar, 0, 0);
    lv_obj_remove_flag(v_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(v_bar, LV_OBJ_FLAG_CLICKABLE);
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
    } else if (target == RONDA_SCREEN_SETTINGS && s_ui.set_scroll) {
        lv_obj_scroll_to_y(s_ui.set_scroll, 0, LV_ANIM_OFF);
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
                           checked ? "Connecting live voice channel " RONDA_AGORA_CHANNEL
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
        ronda_haptic_pulse(15, 50);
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

static void on_setup_ap_btn(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    ronda_haptic_pulse(30, 75);
    ronda_net_toggle_setup_ap();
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

    /* Header Bar (y=14..62, h=48) */
    lv_obj_t *header = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(header, 440, 48);
    lv_obj_set_pos(header, 20, 14);
    style_transparent_row(header, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);

    lv_obj_t *brand_row = lv_obj_create(header);
    lv_obj_set_size(brand_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    style_transparent_row(brand_row, LV_FLEX_ALIGN_START, 4);

    lv_obj_t *brand_ronda = lv_label_create(brand_row);
    lv_label_set_text(brand_ronda, "Ronda");
    lv_obj_set_style_text_font(brand_ronda, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(brand_ronda, COL_INK, 0);

    lv_obj_t *brand_ai = lv_label_create(brand_row);
    lv_label_set_text(brand_ai, "AI");
    lv_obj_set_style_text_font(brand_ai, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(brand_ai, COL_ORANGE, 0);

    lv_obj_t *hdr_right = lv_obj_create(header);
    lv_obj_set_size(hdr_right, LV_SIZE_CONTENT, 40);
    style_transparent_row(hdr_right, LV_FLEX_ALIGN_END, 8);

    create_status_pill(hdr_right, 34,
                       &s_ui.main_wifi_pill, &s_ui.main_wifi_dot, &s_ui.main_wifi_lbl);
    lv_obj_add_flag(s_ui.main_wifi_pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(s_ui.main_wifi_pill, 6);
    lv_obj_add_event_cb(s_ui.main_wifi_pill, on_open_settings, LV_EVENT_CLICKED, NULL);

    lv_obj_t *set_btn = lv_button_create(hdr_right);
    lv_obj_set_size(set_btn, 44, 38);
    style_card_interactive(set_btn, 12);
    lv_obj_set_style_pad_all(set_btn, 0, 0);
    lv_obj_set_ext_click_area(set_btn, 6);
    lv_obj_add_event_cb(set_btn, on_open_settings, LV_EVENT_CLICKED, NULL);
    lv_obj_t *set_ico = lv_label_create(set_btn);
    lv_label_set_text(set_ico, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(set_ico, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(set_ico, COL_INK, 0);
    lv_obj_center(set_ico);

    /* Grounded White Status Card (y=74..226, h=152) */
    lv_obj_t *status_card = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(status_card, 440, 152);
    lv_obj_set_pos(status_card, 20, 74);
    style_card(status_card, 16);
    lv_obj_set_style_pad_hor(status_card, 16, 0);
    lv_obj_set_style_pad_ver(status_card, 14, 0);

    lv_obj_t *st_top = lv_obj_create(status_card);
    lv_obj_set_size(st_top, 408, 28);
    lv_obj_set_pos(st_top, 0, 0);
    style_transparent_row(st_top, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);

    lv_obj_t *agora_row = lv_obj_create(st_top);
    lv_obj_set_size(agora_row, LV_SIZE_CONTENT, 28);
    style_transparent_row(agora_row, LV_FLEX_ALIGN_START, 8);

    s_ui.main_agora_dot = create_dot(agora_row, 9, COL_DOT_IDLE);

    s_ui.main_agora_lbl = lv_label_create(agora_row);
    lv_obj_set_style_text_font(s_ui.main_agora_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.main_agora_lbl, COL_MUTED, 0);
    lv_label_set_text(s_ui.main_agora_lbl, "Agora AI " BULLET_UTF8 " Standby");

    lv_obj_t *lang_btn = lv_button_create(st_top);
    lv_obj_set_size(lang_btn, 46, 26);
    style_btn_inset(lang_btn, 13);
    lv_obj_set_ext_click_area(lang_btn, 12);
    lv_obj_add_event_cb(lang_btn, on_main_lang_pill_tap, LV_EVENT_CLICKED, NULL);
    s_ui.main_lang_lbl = lv_label_create(lang_btn);
    lv_obj_set_style_text_font(s_ui.main_lang_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_lang_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.main_lang_lbl, "EN");
    lv_obj_center(s_ui.main_lang_lbl);

    /* 1px Internal Hairline Divider */
    lv_obj_t *st_div = create_hairline(status_card, 408);
    lv_obj_set_pos(st_div, 0, 38);

    /* Latest Vision AI / Inspection Banner (2 lines max, clean ellipsis) */
    s_ui.main_banner_lbl = lv_label_create(status_card);
    lv_obj_set_size(s_ui.main_banner_lbl, 408, 46);
    lv_obj_set_pos(s_ui.main_banner_lbl, 0, 48);
    lv_obj_set_style_text_font(s_ui.main_banner_lbl, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(s_ui.main_banner_lbl, COL_INK, 0);
    lv_obj_set_style_text_line_space(s_ui.main_banner_lbl, 2, 0);
    lv_label_set_long_mode(s_ui.main_banner_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.main_banner_lbl, "Ready for premises inspection");

    s_ui.main_subtext_lbl = lv_label_create(status_card);
    lv_obj_set_size(s_ui.main_subtext_lbl, 408, 20);
    lv_obj_set_pos(s_ui.main_subtext_lbl, 0, 102);
    lv_obj_set_style_text_font(s_ui.main_subtext_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.main_subtext_lbl, COL_MUTED, 0);
    lv_label_set_long_mode(s_ui.main_subtext_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.main_subtext_lbl, "Tap Snap Evidence or toggle Agora AI");

    /* Full-Width Tactile Hero Button: Snap Evidence (y=238..304, h=66) */
    lv_obj_t *snap_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(snap_btn, 440, 66);
    lv_obj_set_pos(snap_btn, 20, 238);
    style_btn_primary(snap_btn, 16);
    lv_obj_add_event_cb(snap_btn, on_open_camera, LV_EVENT_CLICKED, NULL);

    lv_obj_t *snap_lbl = lv_label_create(snap_btn);
    lv_label_set_text(snap_lbl, LV_SYMBOL_IMAGE "   Snap Evidence");
    lv_obj_set_style_text_font(snap_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(snap_lbl, COL_WHITE, 0);
    lv_obj_center(snap_lbl);

    /* Grounded White Agora AI Assistant Toggle Card (y=316..378, h=62) */
    lv_obj_t *ai_card = lv_obj_create(s_ui.scr_main);
    lv_obj_set_size(ai_card, 440, 62);
    lv_obj_set_pos(ai_card, 20, 316);
    style_card(ai_card, 16);
    lv_obj_set_style_pad_hor(ai_card, 18, 0);
    lv_obj_set_style_pad_ver(ai_card, 10, 0);

    lv_obj_t *ai_title = lv_label_create(ai_card);
    lv_label_set_text(ai_title, "AI Assistant");
    lv_obj_set_style_text_font(ai_title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(ai_title, COL_INK, 0);
    lv_obj_align(ai_title, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *ai_sub = lv_label_create(ai_card);
    lv_label_set_text(ai_sub, "Agora Conversational AI");
    lv_obj_set_style_text_font(ai_sub, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ai_sub, COL_MUTED, 0);
    lv_obj_align(ai_sub, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    s_ui.main_ai_switch = lv_switch_create(ai_card);
    lv_obj_set_size(s_ui.main_ai_switch, 64, 34);
    lv_obj_align(s_ui.main_ai_switch, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_ext_click_area(s_ui.main_ai_switch, 14);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, lv_color_hex(0xDCD8CE), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, lv_color_hex(0xDCD8CE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, COL_ORANGE, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_outline_width(s_ui.main_ai_switch, 0, LV_PART_MAIN);
    lv_obj_set_style_outline_width(s_ui.main_ai_switch, 0, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_bg_color(s_ui.main_ai_switch, COL_WHITE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_ui.main_ai_switch, -3, LV_PART_KNOB);
    lv_obj_set_style_border_width(s_ui.main_ai_switch, 1, LV_PART_KNOB);
    lv_obj_set_style_border_color(s_ui.main_ai_switch, COL_BORDER, LV_PART_KNOB);
    lv_obj_set_style_shadow_width(s_ui.main_ai_switch, 0, LV_PART_KNOB);
    lv_obj_add_event_cb(s_ui.main_ai_switch, on_ai_switch_changed, LV_EVENT_VALUE_CHANGED, NULL);

    /* Bottom 2-Column Balanced Action Cards (y=390..458, h=68) */
    lv_obj_t *chk_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(chk_btn, 214, 68);
    lv_obj_set_pos(chk_btn, 20, 390);
    style_card_interactive(chk_btn, 16);
    lv_obj_set_style_pad_hor(chk_btn, 16, 0);
    lv_obj_set_style_pad_ver(chk_btn, 11, 0);
    lv_obj_add_event_cb(chk_btn, on_open_checklist, LV_EVENT_CLICKED, NULL);

    lv_obj_t *chk_ico = lv_label_create(chk_btn);
    lv_label_set_text(chk_ico, LV_SYMBOL_LIST);
    lv_obj_set_style_text_font(chk_ico, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(chk_ico, COL_INK, 0);
    lv_obj_align(chk_ico, LV_ALIGN_TOP_LEFT, 0, 2);

    s_ui.main_chk_pill = lv_obj_create(chk_btn);
    lv_obj_set_size(s_ui.main_chk_pill, LV_SIZE_CONTENT, 22);
    lv_obj_align(s_ui.main_chk_pill, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_radius(s_ui.main_chk_pill, 11, 0);
    lv_obj_set_style_bg_color(s_ui.main_chk_pill, COL_SURFACE_ALT, 0);
    lv_obj_set_style_bg_opa(s_ui.main_chk_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.main_chk_pill, 0, 0);
    lv_obj_set_style_pad_hor(s_ui.main_chk_pill, 8, 0);
    lv_obj_set_style_pad_ver(s_ui.main_chk_pill, 0, 0);
    lv_obj_remove_flag(s_ui.main_chk_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_ui.main_chk_pill, LV_OBJ_FLAG_CLICKABLE);
    s_ui.main_chk_pill_lbl = lv_label_create(s_ui.main_chk_pill);
    lv_obj_set_style_text_font(s_ui.main_chk_pill_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_chk_pill_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.main_chk_pill_lbl, "0/6");
    lv_obj_center(s_ui.main_chk_pill_lbl);

    lv_obj_t *chk_title = lv_label_create(chk_btn);
    lv_label_set_text(chk_title, "Checklist");
    lv_obj_set_style_text_font(chk_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(chk_title, COL_INK, 0);
    lv_obj_align(chk_title, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    s_ui.main_chk_meta_lbl = lv_label_create(chk_btn);
    lv_label_set_text(s_ui.main_chk_meta_lbl, "");
    lv_obj_set_style_text_font(s_ui.main_chk_meta_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_chk_meta_lbl, COL_ROSE, 0);
    lv_obj_align(s_ui.main_chk_meta_lbl, LV_ALIGN_BOTTOM_RIGHT, 0, -2);

    lv_obj_t *readout_btn = lv_button_create(s_ui.scr_main);
    lv_obj_set_size(readout_btn, 214, 68);
    lv_obj_set_pos(readout_btn, 246, 390);
    style_card_interactive(readout_btn, 16);
    lv_obj_set_style_pad_hor(readout_btn, 16, 0);
    lv_obj_set_style_pad_ver(readout_btn, 11, 0);
    lv_obj_add_event_cb(readout_btn, on_owner_readout, LV_EVENT_CLICKED, NULL);

    lv_obj_t *readout_ico = lv_label_create(readout_btn);
    lv_label_set_text(readout_ico, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_font(readout_ico, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(readout_ico, COL_ORANGE, 0);
    lv_obj_align(readout_ico, LV_ALIGN_TOP_LEFT, 0, 2);

    lv_obj_t *readout_lang_pill = lv_obj_create(readout_btn);
    lv_obj_set_size(readout_lang_pill, 38, 22);
    lv_obj_align(readout_lang_pill, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_radius(readout_lang_pill, 11, 0);
    lv_obj_set_style_bg_color(readout_lang_pill, COL_ORANGE_SOFT, 0);
    lv_obj_set_style_bg_opa(readout_lang_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(readout_lang_pill, 0, 0);
    lv_obj_set_style_pad_all(readout_lang_pill, 0, 0);
    lv_obj_remove_flag(readout_lang_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(readout_lang_pill, LV_OBJ_FLAG_CLICKABLE);
    s_ui.main_readout_lang_lbl = lv_label_create(readout_lang_pill);
    lv_obj_set_style_text_font(s_ui.main_readout_lang_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.main_readout_lang_lbl, COL_ORANGE_INK, 0);
    lv_label_set_text(s_ui.main_readout_lang_lbl, "EN");
    lv_obj_center(s_ui.main_readout_lang_lbl);

    lv_obj_t *readout_title = lv_label_create(readout_btn);
    lv_label_set_text(readout_title, "Owner Readout");
    lv_obj_set_style_text_font(readout_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(readout_title, COL_INK, 0);
    lv_obj_align(readout_title, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

/* ---------- Screen 2: Live Camera Viewfinder ---------- */

static void build_camera_screen(void)
{
    s_ui.scr_camera = lv_obj_create(NULL);
    style_screen(s_ui.scr_camera);

    /* Top Bar (y=14..52) */
    lv_obj_t *back_btn = create_back_pill(s_ui.scr_camera, on_back_to_main);
    lv_obj_set_pos(back_btn, 18, 14);

    lv_obj_t *title = lv_label_create(s_ui.scr_camera);
    lv_label_set_text(title, "Snap Evidence");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 23);

    lv_obj_t *cam_hdr_right = lv_obj_create(s_ui.scr_camera);
    lv_obj_set_size(cam_hdr_right, 132, 38);
    lv_obj_set_pos(cam_hdr_right, 330, 14);
    style_transparent_row(cam_hdr_right, LV_FLEX_ALIGN_END, 0);
    create_status_pill(cam_hdr_right, 32,
                       &s_ui.cam_status_pill, &s_ui.cam_status_dot, &s_ui.cam_status_lbl);

    /* Alabaster-Framed Matte Dark Viewport (444x314, radius=16, 1px border, zero shadow) */
    lv_obj_t *viewport = lv_obj_create(s_ui.scr_camera);
    lv_obj_set_size(viewport, 444, 314);
    lv_obj_set_pos(viewport, 18, 64);
    lv_obj_set_style_bg_color(viewport, COL_VIEW_BG, 0);
    lv_obj_set_style_bg_opa(viewport, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(viewport, 16, 0);
    lv_obj_set_style_border_width(viewport, 1, 0);
    lv_obj_set_style_border_color(viewport, COL_VIEW_BORDER, 0);
    lv_obj_set_style_shadow_width(viewport, 0, 0);
    lv_obj_set_style_pad_all(viewport, 0, 0);
    lv_obj_set_style_clip_corner(viewport, true, 0);
    lv_obj_remove_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.cam_canvas = lv_canvas_create(viewport);
    lv_obj_set_size(s_ui.cam_canvas, s_ui.cam_w, s_ui.cam_h);
    lv_obj_align(s_ui.cam_canvas, LV_ALIGN_CENTER, 0, 0);
    lv_canvas_set_buffer(s_ui.cam_canvas, s_ui.cam_buf,
                         s_ui.cam_w, s_ui.cam_h, LV_COLOR_FORMAT_RGB565);

    /* Subtle International Orange Viewfinder Corner Accents */
    add_viewfinder_corner(viewport, LV_ALIGN_TOP_LEFT, 14, 14);
    add_viewfinder_corner(viewport, LV_ALIGN_TOP_RIGHT, -14, 14);
    add_viewfinder_corner(viewport, LV_ALIGN_BOTTOM_LEFT, 14, -14);
    add_viewfinder_corner(viewport, LV_ALIGN_BOTTOM_RIGHT, -14, -14);

    /* Floating Viewfinder Status Chip */
    lv_obj_t *stream_chip = lv_obj_create(viewport);
    lv_obj_set_size(stream_chip, LV_SIZE_CONTENT, 28);
    lv_obj_align(stream_chip, LV_ALIGN_TOP_LEFT, 24, 22);
    lv_obj_set_style_radius(stream_chip, 14, 0);
    lv_obj_set_style_bg_color(stream_chip, COL_VIEW_BG, 0);
    lv_obj_set_style_bg_opa(stream_chip, LV_OPA_80, 0);
    lv_obj_set_style_border_width(stream_chip, 0, 0);
    lv_obj_set_style_pad_hor(stream_chip, 11, 0);
    lv_obj_set_style_pad_ver(stream_chip, 0, 0);
    lv_obj_set_style_pad_column(stream_chip, 6, 0);
    lv_obj_set_flex_flow(stream_chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(stream_chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(stream_chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(stream_chip, LV_OBJ_FLAG_CLICKABLE);

    s_ui.cam_stream_dot = create_dot(stream_chip, 7, COL_EMERALD);
    s_ui.cam_stream_lbl = lv_label_create(stream_chip);
    lv_label_set_text(s_ui.cam_stream_lbl, "SNAP READY");
    lv_obj_set_style_text_font(s_ui.cam_stream_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.cam_stream_lbl, COL_WHITE, 0);

    /* Empty-Camera Notice Overlay */
    s_ui.cam_no_hw_panel = lv_obj_create(viewport);
    lv_obj_set_size(s_ui.cam_no_hw_panel, 444, 314);
    lv_obj_center(s_ui.cam_no_hw_panel);
    lv_obj_set_style_bg_color(s_ui.cam_no_hw_panel, COL_VIEW_BG, 0);
    lv_obj_set_style_bg_opa(s_ui.cam_no_hw_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.cam_no_hw_panel, 0, 0);
    lv_obj_set_style_radius(s_ui.cam_no_hw_panel, 0, 0);
    lv_obj_set_style_pad_all(s_ui.cam_no_hw_panel, 0, 0);
    lv_obj_remove_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cam_badge = lv_obj_create(s_ui.cam_no_hw_panel);
    lv_obj_set_size(cam_badge, 56, 56);
    lv_obj_align(cam_badge, LV_ALIGN_CENTER, 0, -44);
    lv_obj_set_style_radius(cam_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(cam_badge, COL_VIEW_SURFACE, 0);
    lv_obj_set_style_bg_opa(cam_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cam_badge, 0, 0);
    lv_obj_remove_flag(cam_badge, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cam_ico = lv_label_create(cam_badge);
    lv_label_set_text(cam_ico, LV_SYMBOL_IMAGE);
    lv_obj_set_style_text_font(cam_ico, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(cam_ico, COL_ORANGE, 0);
    lv_obj_center(cam_ico);

    s_ui.cam_no_hw_lbl = lv_label_create(s_ui.cam_no_hw_panel);
    lv_obj_set_width(s_ui.cam_no_hw_lbl, 360);
    lv_obj_set_style_text_align(s_ui.cam_no_hw_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_ui.cam_no_hw_lbl, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(s_ui.cam_no_hw_lbl, COL_WHITE, 0);
    lv_label_set_long_mode(s_ui.cam_no_hw_lbl, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_ui.cam_no_hw_lbl, "Plug camera into Left H2 slot");
    lv_obj_align(s_ui.cam_no_hw_lbl, LV_ALIGN_CENTER, 0, 14);

    lv_obj_t *cam_hint = lv_label_create(s_ui.cam_no_hw_panel);
    lv_label_set_text(cam_hint, "Auto-detects OV3640 / SC101IOT DVP module");
    lv_obj_set_style_text_font(cam_hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(cam_hint, COL_VIEW_MUTED, 0);
    lv_obj_align(cam_hint, LV_ALIGN_CENTER, 0, 48);

    /* Floating White Scan Result Sheet: elevation declared ONCE via shadow (zero border) */
    s_ui.cam_result_card = lv_obj_create(viewport);
    lv_obj_set_size(s_ui.cam_result_card, 420, 138);
    lv_obj_align(s_ui.cam_result_card, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_remove_flag(s_ui.cam_result_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_ui.cam_result_card, COL_SURFACE, 0);
    lv_obj_set_style_bg_opa(s_ui.cam_result_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.cam_result_card, 0, 0);
    lv_obj_set_style_outline_width(s_ui.cam_result_card, 0, 0);
    lv_obj_set_style_radius(s_ui.cam_result_card, 14, 0);
    lv_obj_set_style_shadow_width(s_ui.cam_result_card, 18, 0);
    lv_obj_set_style_shadow_ofs_x(s_ui.cam_result_card, 0, 0);
    lv_obj_set_style_shadow_ofs_y(s_ui.cam_result_card, 6, 0);
    lv_obj_set_style_shadow_opa(s_ui.cam_result_card, 72, 0);
    lv_obj_set_style_shadow_color(s_ui.cam_result_card, COL_INK, 0);
    lv_obj_set_style_pad_hor(s_ui.cam_result_card, 14, 0);
    lv_obj_set_style_pad_ver(s_ui.cam_result_card, 12, 0);
    lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_ui.cam_result_card, on_dismiss_scan_result, LV_EVENT_CLICKED, NULL);

    s_ui.cam_result_sev_pill = lv_obj_create(s_ui.cam_result_card);
    lv_obj_set_size(s_ui.cam_result_sev_pill, LV_SIZE_CONTENT, 26);
    lv_obj_align(s_ui.cam_result_sev_pill, LV_ALIGN_TOP_LEFT, 0, 1);
    lv_obj_set_style_radius(s_ui.cam_result_sev_pill, 13, 0);
    lv_obj_set_style_border_width(s_ui.cam_result_sev_pill, 0, 0);
    lv_obj_set_style_pad_hor(s_ui.cam_result_sev_pill, 11, 0);
    lv_obj_set_style_pad_ver(s_ui.cam_result_sev_pill, 0, 0);
    lv_obj_remove_flag(s_ui.cam_result_sev_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_ui.cam_result_sev_pill, LV_OBJ_FLAG_CLICKABLE);
    s_ui.cam_result_sev_lbl = lv_label_create(s_ui.cam_result_sev_pill);
    lv_obj_set_style_text_font(s_ui.cam_result_sev_lbl, &lv_font_montserrat_12, 0);
    lv_label_set_text(s_ui.cam_result_sev_lbl, "SCANNING");
    lv_obj_center(s_ui.cam_result_sev_lbl);

    s_ui.cam_result_done_btn = lv_button_create(s_ui.cam_result_card);
    lv_obj_set_size(s_ui.cam_result_done_btn, 68, 30);
    lv_obj_align(s_ui.cam_result_done_btn, LV_ALIGN_TOP_RIGHT, 0, -1);
    style_btn_inset(s_ui.cam_result_done_btn, 10);
    lv_obj_set_ext_click_area(s_ui.cam_result_done_btn, 8);
    lv_obj_add_event_cb(s_ui.cam_result_done_btn, on_dismiss_scan_result, LV_EVENT_CLICKED, NULL);
    lv_obj_t *done_lbl = lv_label_create(s_ui.cam_result_done_btn);
    lv_label_set_text(done_lbl, "Done");
    lv_obj_set_style_text_font(done_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(done_lbl, COL_INK, 0);
    lv_obj_center(done_lbl);

    s_ui.cam_result_banner_lbl = lv_label_create(s_ui.cam_result_card);
    lv_obj_set_size(s_ui.cam_result_banner_lbl, 392, 42);
    lv_obj_set_pos(s_ui.cam_result_banner_lbl, 0, 38);
    lv_obj_set_style_text_font(s_ui.cam_result_banner_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.cam_result_banner_lbl, COL_INK, 0);
    lv_obj_set_style_text_line_space(s_ui.cam_result_banner_lbl, 2, 0);
    lv_label_set_long_mode(s_ui.cam_result_banner_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.cam_result_banner_lbl, "Scanning Malaysian Law...");

    s_ui.cam_result_bylaw_lbl = lv_label_create(s_ui.cam_result_card);
    lv_obj_set_size(s_ui.cam_result_bylaw_lbl, 392, 20);
    lv_obj_set_pos(s_ui.cam_result_bylaw_lbl, 0, 88);
    lv_obj_set_style_text_font(s_ui.cam_result_bylaw_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.cam_result_bylaw_lbl, COL_MUTED, 0);
    lv_label_set_long_mode(s_ui.cam_result_bylaw_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.cam_result_bylaw_lbl, "");

    /* Bottom Grounded White Control Bar (y=390..464, h=74, radius=16) */
    lv_obj_t *ctrl_bar = lv_obj_create(s_ui.scr_camera);
    lv_obj_set_size(ctrl_bar, 444, 74);
    lv_obj_set_pos(ctrl_bar, 18, 390);
    style_card(ctrl_bar, 16);
    lv_obj_set_style_pad_hor(ctrl_bar, 10, 0);
    lv_obj_set_style_pad_ver(ctrl_bar, 10, 0);

    lv_obj_t *status_col = lv_obj_create(ctrl_bar);
    lv_obj_set_size(status_col, 134, 52);
    lv_obj_align(status_col, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_opa(status_col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(status_col, 0, 0);
    lv_obj_set_style_pad_all(status_col, 0, 0);
    lv_obj_remove_flag(status_col, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.cam_footer_title_lbl = lv_label_create(status_col);
    lv_label_set_text(s_ui.cam_footer_title_lbl, "Ready");
    lv_obj_set_style_text_font(s_ui.cam_footer_title_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.cam_footer_title_lbl, COL_INK, 0);
    lv_obj_align(s_ui.cam_footer_title_lbl, LV_ALIGN_TOP_LEFT, 0, 5);

    s_ui.cam_footer_sub_lbl = lv_label_create(status_col);
    lv_obj_set_size(s_ui.cam_footer_sub_lbl, 132, 18);
    lv_label_set_long_mode(s_ui.cam_footer_sub_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_ui.cam_footer_sub_lbl, "Vision AI");
    lv_obj_set_style_text_font(s_ui.cam_footer_sub_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.cam_footer_sub_lbl, COL_MUTED, 0);
    lv_obj_align(s_ui.cam_footer_sub_lbl, LV_ALIGN_BOTTOM_LEFT, 0, -5);

    s_ui.cam_snap_btn = lv_button_create(ctrl_bar);
    lv_obj_set_size(s_ui.cam_snap_btn, 276, 54);
    lv_obj_align(s_ui.cam_snap_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    style_btn_primary(s_ui.cam_snap_btn, 12);
    lv_obj_add_event_cb(s_ui.cam_snap_btn, on_snap_scan, LV_EVENT_CLICKED, NULL);

    s_ui.cam_snap_lbl = lv_label_create(s_ui.cam_snap_btn);
    lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
    lv_obj_set_style_text_font(s_ui.cam_snap_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.cam_snap_lbl, COL_WHITE, 0);
    lv_obj_center(s_ui.cam_snap_lbl);
}

/* ---------- Screen 3: 6-Point Malaysian PBT Checklist ---------- */

static void build_checklist_screen(void)
{
    s_ui.scr_checklist = lv_obj_create(NULL);
    style_screen(s_ui.scr_checklist);

    /* Top Header (y=14..52) */
    lv_obj_t *back_btn = create_back_pill(s_ui.scr_checklist, on_back_to_main);
    lv_obj_set_pos(back_btn, 20, 14);

    lv_obj_t *title = lv_label_create(s_ui.scr_checklist);
    lv_label_set_text(title, "PBT Checklist");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 22);

    s_ui.chk_summary_pill = lv_obj_create(s_ui.scr_checklist);
    lv_obj_set_size(s_ui.chk_summary_pill, 66, 32);
    lv_obj_set_pos(s_ui.chk_summary_pill, 394, 17);
    lv_obj_set_style_radius(s_ui.chk_summary_pill, 16, 0);
    lv_obj_set_style_bg_color(s_ui.chk_summary_pill, COL_SURFACE_PILL, 0);
    lv_obj_set_style_bg_opa(s_ui.chk_summary_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.chk_summary_pill, 0, 0);
    lv_obj_set_style_pad_all(s_ui.chk_summary_pill, 0, 0);
    lv_obj_remove_flag(s_ui.chk_summary_pill, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.chk_summary_lbl = lv_label_create(s_ui.chk_summary_pill);
    lv_obj_set_style_text_font(s_ui.chk_summary_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.chk_summary_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.chk_summary_lbl, "0/6");
    lv_obj_center(s_ui.chk_summary_lbl);

    /* Single Unified White Card (6*58 + 5*1 + 8 + 2 = 363px, y=72..435) */
    lv_obj_t *card = lv_obj_create(s_ui.scr_checklist);
    lv_obj_set_size(card, 440, 363);
    lv_obj_set_pos(card, 20, 72);
    style_card(card, 16);
    lv_obj_set_style_clip_corner(card, true, 0);
    lv_obj_set_style_pad_hor(card, 0, 0);
    lv_obj_set_style_pad_ver(card, 4, 0);
    lv_obj_set_style_pad_row(card, 0, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        if (i > 0) {
            create_hairline(card, 408);
        }

        lv_obj_t *row = lv_button_create(card);
        lv_obj_set_size(row, 438, 58);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(row, COL_SURFACE, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, COL_SURFACE_ALT, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_outline_width(row, 0, 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_radius(row, 0, 0);
        lv_obj_set_style_pad_hor(row, 16, 0);
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_add_event_cb(row, on_checklist_item_tap, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        /* Sequence Index 01..06 (5.5:1 AA contrast on white) */
        lv_obj_t *idx_lbl = lv_label_create(row);
        char idx_str[4];
        snprintf(idx_str, sizeof(idx_str), "%02d", i + 1);
        lv_label_set_text(idx_lbl, idx_str);
        lv_obj_set_style_text_font(idx_lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(idx_lbl, COL_MUTED, 0);
        lv_obj_set_style_text_letter_space(idx_lbl, 1, 0);
        lv_obj_align(idx_lbl, LV_ALIGN_LEFT_MID, 0, 0);

        /* Checklist Title */
        lv_obj_t *lbl = lv_label_create(row);
        lv_label_set_text(lbl, RONDA_CHECKLIST_META[i].label);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(lbl, COL_INK, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 36, 0);

        /* Flat Semantic Status Pill (no nested border) */
        lv_obj_t *pill = lv_obj_create(row);
        lv_obj_set_size(pill, 96, 32);
        lv_obj_align(pill, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_style_radius(pill, 16, 0);
        lv_obj_set_style_bg_color(pill, COL_SURFACE_ALT, 0);
        lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(pill, 0, 0);
        lv_obj_set_style_pad_all(pill, 0, 0);
        lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(pill, LV_OBJ_FLAG_CLICKABLE);
        s_ui.chk_row_pill[i] = pill;

        lv_obj_t *pill_lbl = lv_label_create(pill);
        lv_obj_set_style_text_font(pill_lbl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(pill_lbl, COL_MUTED, 0);
        lv_label_set_text(pill_lbl, "OPEN");
        lv_obj_center(pill_lbl);
        s_ui.chk_row_pill_lbl[i] = pill_lbl;
    }

    lv_obj_t *hint = lv_label_create(s_ui.scr_checklist);
    lv_label_set_text(hint, "Tap any row to cycle: Open / Pass / Breach");
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(hint, COL_MUTED, 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);
}

/* ---------- Screen 4: Settings (Physical AI Button Toggle) ---------- */

static lv_obj_t *add_about_kv_row(lv_obj_t *card, const char *key, const char *initial_val,
                                  bool add_top_divider, bool accent_value)
{
    if (add_top_divider) {
        create_hairline(card, 408);
    }

    lv_obj_t *row = lv_obj_create(card);
    lv_obj_set_size(row, 408, 36);
    style_transparent_row(row, LV_FLEX_ALIGN_SPACE_BETWEEN, 8);

    lv_obj_t *k_lbl = lv_label_create(row);
    lv_label_set_text(k_lbl, key);
    lv_obj_set_style_text_font(k_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(k_lbl, COL_MUTED, 0);

    lv_obj_t *v_lbl = lv_label_create(row);
    lv_obj_set_width(v_lbl, 316);
    lv_obj_set_style_text_align(v_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(v_lbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(v_lbl, initial_val);
    lv_obj_set_style_text_font(v_lbl, accent_value ? &lv_font_montserrat_12 : &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(v_lbl, accent_value ? COL_ORANGE_INK : COL_INK, 0);
    return v_lbl;
}

static void build_settings_screen(void)
{
    s_ui.scr_settings = lv_obj_create(NULL);
    style_screen(s_ui.scr_settings);

    /* Top Header (y=14..52) */
    lv_obj_t *title = lv_label_create(s_ui.scr_settings);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(title, COL_INK, 0);
    lv_obj_set_pos(title, 20, 17);

    lv_obj_t *ai_chip = lv_obj_create(s_ui.scr_settings);
    lv_obj_set_size(ai_chip, LV_SIZE_CONTENT, 28);
    lv_obj_set_pos(ai_chip, 248, 19);
    lv_obj_set_style_bg_color(ai_chip, COL_SURFACE_PILL, 0);
    lv_obj_set_style_bg_opa(ai_chip, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ai_chip, 0, 0);
    lv_obj_set_style_radius(ai_chip, 14, 0);
    lv_obj_set_style_pad_hor(ai_chip, 11, 0);
    lv_obj_set_style_pad_ver(ai_chip, 0, 0);
    lv_obj_remove_flag(ai_chip, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ai_chip_lbl = lv_label_create(ai_chip);
    lv_label_set_text(ai_chip_lbl, "AI Btn = Menu");
    lv_obj_set_style_text_font(ai_chip_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ai_chip_lbl, COL_MUTED, 0);
    lv_obj_center(ai_chip_lbl);

    lv_obj_t *back_btn = create_back_pill(s_ui.scr_settings, on_back_to_main);
    lv_obj_set_pos(back_btn, 372, 14);

    /* Scrollable Stack of 4 Grounded White Cards (y=62..480, h=418) */
    lv_obj_t *scroll = lv_obj_create(s_ui.scr_settings);
    s_ui.set_scroll = scroll;
    lv_obj_set_size(scroll, 480, 418);
    lv_obj_set_pos(scroll, 0, 62);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(scroll, 0, 0);
    lv_obj_set_style_outline_width(scroll, 0, 0);
    lv_obj_set_style_pad_left(scroll, 20, 0);
    lv_obj_set_style_pad_right(scroll, 20, 0);
    lv_obj_set_style_pad_top(scroll, 8, 0);
    lv_obj_set_style_pad_bottom(scroll, 22, 0);
    lv_obj_set_style_pad_row(scroll, 10, 0);
    lv_obj_set_flex_flow(scroll, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(scroll, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_width(scroll, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(scroll, COL_BORDER_PRESS, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(scroll, 4, LV_PART_SCROLLBAR);

    /* --- Card 1: Wi-Fi & Server --- */
    lv_obj_t *wifi_card = lv_obj_create(scroll);
    lv_obj_set_size(wifi_card, 440, LV_SIZE_CONTENT);
    style_card(wifi_card, 16);
    lv_obj_set_style_pad_hor(wifi_card, 16, 0);
    lv_obj_set_style_pad_ver(wifi_card, 14, 0);
    lv_obj_set_style_pad_row(wifi_card, 10, 0);
    lv_obj_set_flex_flow(wifi_card, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *wifi_top = lv_obj_create(wifi_card);
    lv_obj_set_size(wifi_top, 408, LV_SIZE_CONTENT);
    style_transparent_row(wifi_top, LV_FLEX_ALIGN_SPACE_BETWEEN, 8);

    s_ui.set_wifi_ssid_lbl = lv_label_create(wifi_top);
    lv_obj_set_width(s_ui.set_wifi_ssid_lbl, 272);
    lv_label_set_long_mode(s_ui.set_wifi_ssid_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_ui.set_wifi_ssid_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.set_wifi_ssid_lbl, COL_INK, 0);
    lv_label_set_text(s_ui.set_wifi_ssid_lbl, LV_SYMBOL_WIFI "  Wi-Fi");

    create_status_pill(wifi_top, 26,
                       &s_ui.set_wifi_badge, &s_ui.set_wifi_badge_dot, &s_ui.set_wifi_badge_lbl);

    s_ui.set_wifi_ip_lbl = lv_label_create(wifi_card);
    lv_obj_set_width(s_ui.set_wifi_ip_lbl, 408);
    lv_label_set_long_mode(s_ui.set_wifi_ip_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_ui.set_wifi_ip_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_wifi_ip_lbl, COL_MUTED, 0);
    lv_label_set_text(s_ui.set_wifi_ip_lbl, "IP: Not Connected");

    /* Flat soft-orange AP instruction tint (no nested border; visible only when AP active) */
    s_ui.set_ap_banner = lv_obj_create(wifi_card);
    lv_obj_set_size(s_ui.set_ap_banner, 408, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(s_ui.set_ap_banner, COL_ORANGE_SOFT, 0);
    lv_obj_set_style_bg_opa(s_ui.set_ap_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.set_ap_banner, 0, 0);
    lv_obj_set_style_radius(s_ui.set_ap_banner, 10, 0);
    lv_obj_set_style_pad_hor(s_ui.set_ap_banner, 12, 0);
    lv_obj_set_style_pad_ver(s_ui.set_ap_banner, 9, 0);
    lv_obj_remove_flag(s_ui.set_ap_banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_ui.set_ap_banner, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *ap_banner_lbl = lv_label_create(s_ui.set_ap_banner);
    lv_obj_set_width(ap_banner_lbl, 384);
    lv_label_set_long_mode(ap_banner_lbl, LV_LABEL_LONG_WRAP);
    lv_label_set_text(ap_banner_lbl, "Join Wi-Fi: " RONDA_SETUP_AP_SSID " -> " RONDA_SETUP_AP_URL);
    lv_obj_set_style_text_font(ap_banner_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ap_banner_lbl, COL_ORANGE_INK, 0);

    lv_obj_t *wifi_btns = lv_obj_create(wifi_card);
    lv_obj_set_size(wifi_btns, 408, 48);
    style_transparent_row(wifi_btns, LV_FLEX_ALIGN_SPACE_BETWEEN, 10);

    lv_obj_t *reconn_btn = lv_button_create(wifi_btns);
    lv_obj_set_size(reconn_btn, 162, 48);
    style_btn_inset(reconn_btn, 12);
    lv_obj_add_event_cb(reconn_btn, on_wifi_reconnect_btn, LV_EVENT_CLICKED, NULL);
    lv_obj_t *reconn_lbl = lv_label_create(reconn_btn);
    lv_label_set_text(reconn_lbl, LV_SYMBOL_REFRESH " Reconnect");
    lv_obj_set_style_text_font(reconn_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(reconn_lbl, COL_INK, 0);
    lv_obj_center(reconn_lbl);

    s_ui.set_ap_btn = lv_button_create(wifi_btns);
    lv_obj_set_size(s_ui.set_ap_btn, 236, 48);
    style_btn_primary(s_ui.set_ap_btn, 12);
    lv_obj_add_event_cb(s_ui.set_ap_btn, on_setup_ap_btn, LV_EVENT_CLICKED, NULL);
    s_ui.set_ap_btn_lbl = lv_label_create(s_ui.set_ap_btn);
    lv_label_set_text(s_ui.set_ap_btn_lbl, LV_SYMBOL_WIFI " Setup Wi-Fi / URL");
    lv_obj_set_style_text_font(s_ui.set_ap_btn_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_ap_btn_lbl, COL_WHITE, 0);
    lv_obj_center(s_ui.set_ap_btn_lbl);

    /* --- Card 2: Speaker Volume --- */
    lv_obj_t *vol_card = lv_obj_create(scroll);
    lv_obj_set_size(vol_card, 440, LV_SIZE_CONTENT);
    style_card(vol_card, 16);
    lv_obj_set_style_pad_hor(vol_card, 16, 0);
    lv_obj_set_style_pad_ver(vol_card, 14, 0);
    lv_obj_set_style_pad_row(vol_card, 12, 0);
    lv_obj_set_flex_flow(vol_card, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *vol_top = lv_obj_create(vol_card);
    lv_obj_set_size(vol_top, 408, LV_SIZE_CONTENT);
    style_transparent_row(vol_top, LV_FLEX_ALIGN_SPACE_BETWEEN, 0);

    lv_obj_t *vol_title = lv_label_create(vol_top);
    lv_label_set_text(vol_title, LV_SYMBOL_VOLUME_MAX "  Volume");
    lv_obj_set_style_text_font(vol_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(vol_title, COL_INK, 0);

    s_ui.set_vol_lbl = lv_label_create(vol_top);
    lv_label_set_text(s_ui.set_vol_lbl, "70%");
    lv_obj_set_style_text_font(s_ui.set_vol_lbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.set_vol_lbl, COL_ORANGE, 0);

    lv_obj_t *vol_ctrl = lv_obj_create(vol_card);
    lv_obj_set_size(vol_ctrl, 408, 44);
    style_transparent_row(vol_ctrl, LV_FLEX_ALIGN_SPACE_BETWEEN, 12);

    lv_obj_t *vol_minus = lv_button_create(vol_ctrl);
    lv_obj_set_size(vol_minus, 44, 44);
    style_btn_inset(vol_minus, 12);
    lv_obj_set_ext_click_area(vol_minus, 6);
    lv_obj_add_event_cb(vol_minus, on_vol_minus, LV_EVENT_CLICKED, NULL);
    s_ui.set_vol_minus_lbl = lv_label_create(vol_minus);
    lv_label_set_text(s_ui.set_vol_minus_lbl, LV_SYMBOL_MINUS);
    lv_obj_set_style_text_font(s_ui.set_vol_minus_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.set_vol_minus_lbl, COL_INK, 0);
    lv_obj_center(s_ui.set_vol_minus_lbl);

    s_ui.set_vol_bar = lv_bar_create(vol_ctrl);
    lv_obj_set_size(s_ui.set_vol_bar, 296, 12);
    lv_bar_set_range(s_ui.set_vol_bar, 0, 100);
    lv_bar_set_value(s_ui.set_vol_bar, 70, LV_ANIM_OFF);
    lv_obj_set_style_radius(s_ui.set_vol_bar, 6, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.set_vol_bar, COL_DIVIDER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ui.set_vol_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.set_vol_bar, 6, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_ui.set_vol_bar, COL_ORANGE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_ui.set_vol_bar, LV_OPA_COVER, LV_PART_INDICATOR);

    lv_obj_t *vol_plus = lv_button_create(vol_ctrl);
    lv_obj_set_size(vol_plus, 44, 44);
    style_btn_inset(vol_plus, 12);
    lv_obj_set_ext_click_area(vol_plus, 6);
    lv_obj_add_event_cb(vol_plus, on_vol_plus, LV_EVENT_CLICKED, NULL);
    s_ui.set_vol_plus_lbl = lv_label_create(vol_plus);
    lv_label_set_text(s_ui.set_vol_plus_lbl, LV_SYMBOL_PLUS);
    lv_obj_set_style_text_font(s_ui.set_vol_plus_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.set_vol_plus_lbl, COL_INK, 0);
    lv_obj_center(s_ui.set_vol_plus_lbl);

    /* --- Card 3: Shop-Owner Language (Inline 4-Segment Selector) --- */
    lv_obj_t *lang_card = lv_obj_create(scroll);
    lv_obj_set_size(lang_card, 440, LV_SIZE_CONTENT);
    style_card(lang_card, 16);
    lv_obj_set_style_pad_hor(lang_card, 16, 0);
    lv_obj_set_style_pad_ver(lang_card, 14, 0);
    lv_obj_set_style_pad_row(lang_card, 10, 0);
    lv_obj_set_flex_flow(lang_card, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *lang_hdr = lv_label_create(lang_card);
    lv_label_set_text(lang_hdr, "Shop-Owner Language");
    lv_obj_set_style_text_font(lang_hdr, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lang_hdr, COL_INK, 0);

    lv_obj_t *seg_track = lv_obj_create(lang_card);
    lv_obj_set_size(seg_track, 408, 48);
    lv_obj_set_style_bg_color(seg_track, COL_SURFACE_ALT, 0);
    lv_obj_set_style_bg_opa(seg_track, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(seg_track, 0, 0);
    lv_obj_set_style_radius(seg_track, 12, 0);
    lv_obj_set_style_pad_all(seg_track, 4, 0);
    lv_obj_set_style_pad_column(seg_track, 4, 0);
    lv_obj_set_flex_flow(seg_track, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(seg_track, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(seg_track, LV_OBJ_FLAG_SCROLLABLE);

    for (uint8_t i = 0; i < RONDA_LANG_COUNT; ++i) {
        lv_obj_t *btn = lv_button_create(seg_track);
        lv_obj_set_size(btn, 97, 40);
        style_btn_inset(btn, 9);
        lv_obj_set_ext_click_area(btn, 6);
        lv_obj_add_event_cb(btn, on_lang_select, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        s_ui.set_lang_btn[i] = btn;

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, RONDA_LANG_META[i].code);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(lbl, COL_INK, 0);
        lv_obj_center(lbl);
        s_ui.set_lang_btn_lbl[i] = lbl;
    }

    s_ui.set_lang_name_lbl = lv_label_create(lang_card);
    lv_label_set_text(s_ui.set_lang_name_lbl, "English (EN)");
    lv_obj_set_style_text_font(s_ui.set_lang_name_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_ui.set_lang_name_lbl, COL_MUTED, 0);

    /* --- Card 4: Device About --- */
    lv_obj_t *about_card = lv_obj_create(scroll);
    lv_obj_set_size(about_card, 440, LV_SIZE_CONTENT);
    style_card(about_card, 16);
    lv_obj_set_style_pad_hor(about_card, 16, 0);
    lv_obj_set_style_pad_ver(about_card, 6, 0);
    lv_obj_set_style_pad_row(about_card, 0, 0);
    lv_obj_set_flex_flow(about_card, LV_FLEX_FLOW_COLUMN);

    (void)add_about_kv_row(about_card, "Hardware", RONDA_HARDWARE_LABEL, false, false);
    (void)add_about_kv_row(about_card, "Firmware", RONDA_FIRMWARE_LABEL, true, false);
    s_ui.set_about_mac_lbl = add_about_kv_row(about_card, "MAC", "00:00:00:00:00:00", true, false);
    s_ui.set_about_url_lbl = add_about_kv_row(about_card, "Server", RONDA_SERVER_BASE_URL, true, true);
    (void)add_about_kv_row(about_card, "Agora", RONDA_AGORA_CHANNEL, true, false);
}

/* ---------- Live State Synchronization to Widgets ---------- */

static void apply_status_pill(lv_obj_t *pill, lv_obj_t *dot, lv_obj_t *lbl,
                              lv_color_t bg, lv_color_t dot_col, lv_color_t text_col,
                              const char *text)
{
    lv_obj_set_style_bg_color(pill, bg, 0);
    lv_obj_set_style_bg_color(dot, dot_col, 0);
    lv_obj_set_style_text_color(lbl, text_col, 0);
    lv_label_set_text(lbl, text);
}

static void refresh_all_ui_locked(void)
{
    ronda_state_t st;
    ronda_state_get(&st);

    const ronda_lang_meta_t *lang = &RONDA_LANG_META[st.lang_idx < RONDA_LANG_COUNT ? st.lang_idx : 0];
    s_syncing_widgets = true;

    /* 1. Main Menu */
    if (st.ap_mode_active) {
        apply_status_pill(s_ui.main_wifi_pill, s_ui.main_wifi_dot, s_ui.main_wifi_lbl,
                          COL_ORANGE_SOFT, COL_ORANGE, COL_ORANGE_INK, "AP SETUP");
    } else if (st.wifi_connected) {
        apply_status_pill(s_ui.main_wifi_pill, s_ui.main_wifi_dot, s_ui.main_wifi_lbl,
                          COL_EMERALD_SOFT, COL_EMERALD, COL_EMERALD, "WIFI OK");
    } else if (st.wifi_connecting) {
        apply_status_pill(s_ui.main_wifi_pill, s_ui.main_wifi_dot, s_ui.main_wifi_lbl,
                          COL_AMBER_SOFT, COL_AMBER, COL_AMBER, "JOINING");
    } else {
        apply_status_pill(s_ui.main_wifi_pill, s_ui.main_wifi_dot, s_ui.main_wifi_lbl,
                          COL_SURFACE_PILL, COL_DOT_IDLE, COL_MUTED, "OFFLINE");
    }

    lv_label_set_text(s_ui.main_lang_lbl, lang->code);
    lv_label_set_text(s_ui.main_readout_lang_lbl, lang->code);

    if (st.ai_online) {
        lv_obj_set_style_bg_color(s_ui.main_agora_dot, COL_EMERALD, 0);
        lv_obj_set_style_text_color(s_ui.main_agora_lbl, COL_EMERALD, 0);
        lv_label_set_text(s_ui.main_agora_lbl, "Agora AI " BULLET_UTF8 " Live");
        lv_obj_add_state(s_ui.main_ai_switch, LV_STATE_CHECKED);
    } else {
        lv_obj_set_style_bg_color(s_ui.main_agora_dot, COL_DOT_IDLE, 0);
        lv_obj_set_style_text_color(s_ui.main_agora_lbl, COL_MUTED, 0);
        lv_label_set_text(s_ui.main_agora_lbl, "Agora AI " BULLET_UTF8 " Standby");
        lv_obj_remove_state(s_ui.main_ai_switch, LV_STATE_CHECKED);
    }

    lv_label_set_text(s_ui.main_banner_lbl, st.banner);
    lv_label_set_text(s_ui.main_subtext_lbl, st.subtext);

    int pass_cnt = 0;
    int viol_cnt = 0;
    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        if (st.checklist[i] == RONDA_CHK_PASS) {
            pass_cnt++;
        } else if (st.checklist[i] == RONDA_CHK_VIOLATION) {
            viol_cnt++;
        }
    }
    int done_cnt = pass_cnt + viol_cnt;

    char ratio_buf[16];
    snprintf(ratio_buf, sizeof(ratio_buf), "%d/%d", done_cnt, RONDA_CHECKLIST_COUNT);
    lv_label_set_text(s_ui.main_chk_pill_lbl, ratio_buf);

    if (viol_cnt > 0) {
        lv_obj_set_style_bg_color(s_ui.main_chk_pill, COL_ROSE_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.main_chk_pill_lbl, COL_ROSE, 0);
        char breach_buf[20];
        snprintf(breach_buf, sizeof(breach_buf), "%d breach", viol_cnt);
        lv_label_set_text(s_ui.main_chk_meta_lbl, breach_buf);
    } else if (done_cnt == RONDA_CHECKLIST_COUNT) {
        lv_obj_set_style_bg_color(s_ui.main_chk_pill, COL_EMERALD_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.main_chk_pill_lbl, COL_EMERALD, 0);
        lv_label_set_text(s_ui.main_chk_meta_lbl, "");
    } else {
        lv_obj_set_style_bg_color(s_ui.main_chk_pill, COL_SURFACE_ALT, 0);
        lv_obj_set_style_text_color(s_ui.main_chk_pill_lbl, COL_INK, 0);
        lv_label_set_text(s_ui.main_chk_meta_lbl, "");
    }

    /* 2. Camera Screen */
    if (st.scan_in_progress) {
        apply_status_pill(s_ui.cam_status_pill, s_ui.cam_status_dot, s_ui.cam_status_lbl,
                          COL_ORANGE_SOFT, COL_ORANGE, COL_ORANGE_INK, "SCANNING");
        lv_obj_set_style_bg_color(s_ui.cam_stream_dot, COL_ORANGE, 0);
        lv_label_set_text(s_ui.cam_stream_lbl, "SCANNING...");
        lv_label_set_text(s_ui.cam_snap_lbl, "SCANNING...");
        lv_obj_set_style_opa(s_ui.cam_snap_btn, LV_OPA_70, 0);
        lv_label_set_text(s_ui.cam_footer_title_lbl, "Scanning");
        lv_label_set_text(s_ui.cam_footer_sub_lbl, "Vision AI");
    } else if (st.camera_ready) {
        apply_status_pill(s_ui.cam_status_pill, s_ui.cam_status_dot, s_ui.cam_status_lbl,
                          COL_EMERALD_SOFT, COL_EMERALD, COL_EMERALD, "LIVE H2");
        lv_obj_set_style_bg_color(s_ui.cam_stream_dot, st.wifi_connected ? COL_EMERALD : COL_AMBER, 0);
        lv_label_set_text(s_ui.cam_stream_lbl, st.wifi_connected ? "SNAP READY" : "NO WIFI");
        lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
        lv_obj_set_style_opa(s_ui.cam_snap_btn, LV_OPA_COVER, 0);
        lv_label_set_text(s_ui.cam_footer_title_lbl, st.wifi_connected ? "Ready" : "No Wi-Fi");
        lv_label_set_text(s_ui.cam_footer_sub_lbl, st.wifi_connected ? "Vision AI" : "Offline");
    } else {
        apply_status_pill(s_ui.cam_status_pill, s_ui.cam_status_dot, s_ui.cam_status_lbl,
                          COL_AMBER_SOFT, COL_AMBER, COL_AMBER, "NO CAM");
        lv_obj_set_style_bg_color(s_ui.cam_stream_dot, COL_AMBER, 0);
        lv_label_set_text(s_ui.cam_stream_lbl, "H2 STANDBY");
        lv_label_set_text(s_ui.cam_snap_lbl, "SNAP & SCAN");
        lv_obj_set_style_opa(s_ui.cam_snap_btn, LV_OPA_COVER, 0);
        lv_label_set_text(s_ui.cam_footer_title_lbl, "No Camera");
        lv_label_set_text(s_ui.cam_footer_sub_lbl, "Left H2 slot");
    }

    if (st.camera_ready) {
        lv_obj_add_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_HIDDEN);
    } else {
        const char *cam_msg = (st.camera_status[0] != '\0' &&
                               strcasecmp(st.camera_status, "Plug Camera into Left H2") != 0)
                                  ? st.camera_status
                                  : "Plug camera into Left H2 slot";
        lv_label_set_text(s_ui.cam_no_hw_lbl, cam_msg);
        lv_obj_remove_flag(s_ui.cam_no_hw_panel, LV_OBJ_FLAG_HIDDEN);
    }

    if (st.scan_result_visible) {
        lv_obj_remove_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_ui.cam_result_card);
        lv_label_set_text(s_ui.cam_result_sev_lbl, st.scan_severity);
        lv_label_set_text(s_ui.cam_result_banner_lbl, st.scan_banner);
        lv_label_set_text(s_ui.cam_result_bylaw_lbl, st.scan_bylaw);

        if (st.scan_in_progress) {
            lv_obj_add_flag(s_ui.cam_result_done_btn, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(s_ui.cam_result_done_btn, LV_OBJ_FLAG_HIDDEN);
        }

        if (strcasecmp(st.scan_severity, "COMPLIANT") == 0 ||
            strcasecmp(st.scan_severity, "PASS") == 0 ||
            strcasecmp(st.scan_severity, "VERIFIED") == 0 ||
            strcasecmp(st.scan_severity, "LOW") == 0) {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_EMERALD_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_EMERALD, 0);
        } else if (strcasecmp(st.scan_severity, "CRITICAL") == 0 ||
                   strcasecmp(st.scan_severity, "HIGH") == 0 ||
                   strcasecmp(st.scan_severity, "VIOLATION") == 0 ||
                   strcasecmp(st.scan_severity, "BREACH") == 0 ||
                   strcasecmp(st.scan_severity, "ERROR") == 0) {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_ROSE_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_ROSE, 0);
        } else if (strcasecmp(st.scan_severity, "WARNING") == 0 ||
                   strcasecmp(st.scan_severity, "MEDIUM") == 0 ||
                   strcasecmp(st.scan_severity, "OFFLINE") == 0) {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_AMBER_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_AMBER, 0);
        } else {
            lv_obj_set_style_bg_color(s_ui.cam_result_sev_pill, COL_ORANGE_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.cam_result_sev_lbl, COL_ORANGE_INK, 0);
        }
    } else {
        lv_obj_add_flag(s_ui.cam_result_card, LV_OBJ_FLAG_HIDDEN);
    }

    /* 3. Checklist Screen */
    lv_label_set_text(s_ui.chk_summary_lbl, ratio_buf);
    if (viol_cnt > 0) {
        lv_obj_set_style_bg_color(s_ui.chk_summary_pill, COL_ROSE_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.chk_summary_lbl, COL_ROSE, 0);
    } else if (done_cnt == RONDA_CHECKLIST_COUNT) {
        lv_obj_set_style_bg_color(s_ui.chk_summary_pill, COL_EMERALD_SOFT, 0);
        lv_obj_set_style_text_color(s_ui.chk_summary_lbl, COL_EMERALD, 0);
    } else {
        lv_obj_set_style_bg_color(s_ui.chk_summary_pill, COL_SURFACE_PILL, 0);
        lv_obj_set_style_text_color(s_ui.chk_summary_lbl, COL_INK, 0);
    }

    for (int i = 0; i < RONDA_CHECKLIST_COUNT; ++i) {
        ronda_chk_status_t cst = st.checklist[i];
        if (cst == RONDA_CHK_PASS) {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_EMERALD_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_EMERALD, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], LV_SYMBOL_OK " PASS");
        } else if (cst == RONDA_CHK_VIOLATION) {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_ROSE_SOFT, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_ROSE, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], "BREACH");
        } else {
            lv_obj_set_style_bg_color(s_ui.chk_row_pill[i], COL_SURFACE_ALT, 0);
            lv_obj_set_style_text_color(s_ui.chk_row_pill_lbl[i], COL_MUTED, 0);
            lv_label_set_text(s_ui.chk_row_pill_lbl[i], "OPEN");
        }
    }

    /* 4. Settings Screen */
    if (st.ap_mode_active) {
        lv_label_set_text(s_ui.set_wifi_ssid_lbl, LV_SYMBOL_WIFI "  Setup Portal");
        lv_label_set_text(s_ui.set_wifi_ip_lbl, "Hotspot active for Wi-Fi & Server URL");
        apply_status_pill(s_ui.set_wifi_badge, s_ui.set_wifi_badge_dot, s_ui.set_wifi_badge_lbl,
                          COL_ORANGE_SOFT, COL_ORANGE, COL_ORANGE_INK, "AP SETUP");
        lv_obj_remove_flag(s_ui.set_ap_banner, LV_OBJ_FLAG_HIDDEN);

        lv_obj_set_style_bg_color(s_ui.set_ap_btn, COL_INK, 0);
        lv_obj_set_style_bg_color(s_ui.set_ap_btn, lv_color_hex(0x2B2A27), LV_STATE_PRESSED);
        lv_label_set_text(s_ui.set_ap_btn_lbl, LV_SYMBOL_CLOSE " Stop Setup AP");
    } else {
        char ssid_line[64];
        snprintf(ssid_line, sizeof(ssid_line), LV_SYMBOL_WIFI "  %s", st.wifi_ssid);
        lv_label_set_text(s_ui.set_wifi_ssid_lbl, ssid_line);

        char ip_line[64];
        snprintf(ip_line, sizeof(ip_line), "IP: %s  " BULLET_UTF8 "  %s",
                 st.wifi_ip,
                 st.server_reachable ? "Server live" : (st.wifi_connected ? "LAN ready" : "Offline"));
        lv_label_set_text(s_ui.set_wifi_ip_lbl, ip_line);
        lv_obj_add_flag(s_ui.set_ap_banner, LV_OBJ_FLAG_HIDDEN);

        if (st.wifi_connected) {
            apply_status_pill(s_ui.set_wifi_badge, s_ui.set_wifi_badge_dot, s_ui.set_wifi_badge_lbl,
                              COL_EMERALD_SOFT, COL_EMERALD, COL_EMERALD, "WIFI OK");
        } else if (st.wifi_connecting) {
            apply_status_pill(s_ui.set_wifi_badge, s_ui.set_wifi_badge_dot, s_ui.set_wifi_badge_lbl,
                              COL_AMBER_SOFT, COL_AMBER, COL_AMBER, "JOINING");
        } else {
            apply_status_pill(s_ui.set_wifi_badge, s_ui.set_wifi_badge_dot, s_ui.set_wifi_badge_lbl,
                              COL_SURFACE_ALT, COL_DOT_IDLE, COL_MUTED, "OFFLINE");
        }

        lv_obj_set_style_bg_color(s_ui.set_ap_btn, COL_ORANGE, 0);
        lv_obj_set_style_bg_color(s_ui.set_ap_btn, COL_ORANGE_PRESS, LV_STATE_PRESSED);
        lv_label_set_text(s_ui.set_ap_btn_lbl, LV_SYMBOL_WIFI " Setup Wi-Fi / URL");
    }

    char vol_str[16];
    snprintf(vol_str, sizeof(vol_str), "%u%%", (unsigned)st.volume);
    lv_label_set_text(s_ui.set_vol_lbl, vol_str);
    if (lv_bar_get_value(s_ui.set_vol_bar) != (int32_t)st.volume) {
        lv_bar_set_value(s_ui.set_vol_bar, (int32_t)st.volume, LV_ANIM_OFF);
    }
    lv_obj_set_style_text_color(s_ui.set_vol_minus_lbl, st.volume == 0 ? COL_DOT_IDLE : COL_INK, 0);
    lv_obj_set_style_text_color(s_ui.set_vol_plus_lbl, st.volume >= 100 ? COL_DOT_IDLE : COL_INK, 0);

    lv_label_set_text(s_ui.set_lang_name_lbl, lang->display);
    for (uint8_t i = 0; i < RONDA_LANG_COUNT; ++i) {
        if (i == st.lang_idx) {
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_ORANGE, 0);
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_ORANGE_PRESS, LV_STATE_PRESSED);
            lv_obj_set_style_text_color(s_ui.set_lang_btn_lbl[i], COL_WHITE, 0);
        } else {
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_SURFACE_ALT, 0);
            lv_obj_set_style_bg_color(s_ui.set_lang_btn[i], COL_SURFACE_PRESS, LV_STATE_PRESSED);
            lv_obj_set_style_text_color(s_ui.set_lang_btn_lbl[i], COL_INK, 0);
        }
    }

    lv_label_set_text(s_ui.set_about_mac_lbl, st.mac_str);

    char srv_url[128];
    ronda_state_get_server_url(srv_url, sizeof(srv_url));
    lv_label_set_text(s_ui.set_about_url_lbl, srv_url);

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
    ESP_LOGI(TAG, "RondaAI Impeccable Swiss Industrial LVGL UI ready (480x480)");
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
