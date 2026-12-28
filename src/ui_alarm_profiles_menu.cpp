#include "ui_alarm_profiles_menu.h"

#include "manager_alarm.h"
#include "manager_audio.h"
#include "manager_storage.h"

#include <cstdio>
#include <string.h>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
static constexpr int HEADER_H = 34;
static constexpr int CONTENT_Y = 36;
static constexpr int CONTENT_H = DISP_H - CONTENT_Y;

static constexpr uint8_t FIELD_COUNT = 5;   // 5 profiles
static constexpr uint8_t VISIBLE_COLS = 5;
static constexpr uint8_t LEVEL_COUNT = (FIELD_COUNT + VISIBLE_COLS - 1) / VISIBLE_COLS;
static constexpr int PAGE_DOT_W = 16;
static constexpr int CONTENT_PAD_X = 6;
static constexpr int CONTENT_GAP_X = 4;
static constexpr int MAIN_COL_START_X = CONTENT_PAD_X + PAGE_DOT_W;
static constexpr int MAIN_COL_AVAILABLE_W = DISP_W - MAIN_COL_START_X - CONTENT_PAD_X;
static constexpr int COL_W = (MAIN_COL_AVAILABLE_W - ((VISIBLE_COLS - 1) * CONTENT_GAP_X)) / VISIBLE_COLS;
static constexpr int TITLE_H = 22;
static constexpr int ROW_W = 75;
static constexpr int ROW_H = 36;
static constexpr int ROW_GAP = 2;
static constexpr int TIME_Y = TITLE_H + ROW_GAP;
static constexpr int TOGGLE_Y = TIME_Y + ROW_H + ROW_GAP;

static constexpr uint8_t TOTAL_ITEMS = FIELD_COUNT * 2; // 10 cursor positions: P0t..P4t, P4T..P0T

// Profile editor sizing (matching alarm settings menu formatting)
static constexpr int PF_TITLE_H = 34;
static constexpr int PF_SHELL_W = 75;
static constexpr int PF_SHELL_H = 68;
static constexpr int PF_SHELL_Y = PF_TITLE_H + 2;

static constexpr uint8_t ALARM_NAME_MAX = 10;
static constexpr uint8_t KB_KEY_COUNT = 39;
static constexpr uint8_t KB_COLS = 13;

// ── State ──────────────────────────────────────────────────────────────────────

static lv_obj_t *g_screen = nullptr;
static lv_obj_t *g_header_cancel_bg = nullptr;
static lv_obj_t *g_header_accept_bg = nullptr;
static lv_timer_t *g_header_flash_timer = nullptr;

static lv_obj_t *g_time_widgets[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_time_labels[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_toggle_widgets[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_toggle_labels[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_title_labels[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_level_dots[LEVEL_COUNT] = {nullptr};

static uint8_t g_cursor = 0;           // 0-9 row-wise: P0time..P4time, P0toggle..P4toggle
static bool g_enabled[FIELD_COUNT] = {false};

// ── Profile editor state ───────────────────────────────────────────────────────

static lv_obj_t *g_profile_screen = nullptr;
static lv_obj_t *g_profile_header_cancel_bg = nullptr;
static lv_obj_t *g_profile_header_accept_bg = nullptr;
static lv_obj_t *g_pf_widgets[3] = {nullptr};
static lv_obj_t *g_pf_arcs[3] = {nullptr};
static lv_obj_t *g_pf_titles[3] = {nullptr};
static lv_obj_t *g_pf_labels[3] = {nullptr};
static bool g_profile_open = false;
static uint8_t g_profile_idx = 0;
static uint8_t g_profile_sel = 0;
static AlarmProfile g_profile_edit = {};
// ── Keyboard state ─────────────────────────────────────────────────────────────

static lv_obj_t *g_kb_screen = nullptr;
static lv_obj_t *g_kb_header_cancel_bg = nullptr;
static lv_obj_t *g_kb_header_accept_bg = nullptr;
static lv_obj_t *g_kb_text_label = nullptr;
static lv_obj_t *g_kb_keys[KB_KEY_COUNT] = {nullptr};
static lv_obj_t *g_kb_key_labels[KB_KEY_COUNT] = {nullptr};
static bool g_kb_open = false;
static bool g_kb_lower = false;
static uint8_t g_kb_focus = 0;
static char g_kb_backup[ALARM_NAME_MAX + 1] = {0};

// ── Timers ─────────────────────────────────────────────────────────────────────

static lv_timer_t *g_modal_close_timer = nullptr;
static lv_timer_t *g_pending_action_timer = nullptr;
static UiAlarmProfilesAction g_pending_action = UiAlarmProfilesAction::NONE;
static UiAlarmProfilesAction g_deferred_action = UiAlarmProfilesAction::NONE;

enum class ModalCloseAction : uint8_t {
    NONE = 0,
    PROFILE_CANCEL,
    PROFILE_ACCEPT,
    KB_CANCEL,
    KB_ACCEPT,
};

static ModalCloseAction g_modal_close_action = ModalCloseAction::NONE;

// ── Helpers ────────────────────────────────────────────────────────────────────

static void close_profile_window(bool apply_changes);
static void close_kb_window(bool apply_changes);

static uint8_t clamp_u8(uint8_t v, uint8_t lo, uint8_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint8_t wrap_u8(uint8_t value, int32_t delta, uint8_t min_v, uint8_t max_v) {
    const int32_t range = (int32_t)max_v - (int32_t)min_v + 1;
    int32_t normalized = ((int32_t)value - (int32_t)min_v + delta) % range;
    if (normalized < 0) normalized += range;
    return (uint8_t)((int32_t)min_v + normalized);
}

static void copy_str(char *dst, size_t dst_len, const char *src) {
    if (!dst || dst_len == 0) return;
    dst[0] = '\0';
    if (!src) return;
    strncpy(dst, src, dst_len - 1);
    dst[dst_len - 1] = '\0';
}
// ── Header flash ───────────────────────────────────────────────────────────────

static lv_obj_t *current_cancel_bg() {
    if (g_kb_open) return g_kb_header_cancel_bg;
    if (g_profile_open) return g_profile_header_cancel_bg;
    return g_header_cancel_bg;
}

static lv_obj_t *current_accept_bg() {
    if (g_kb_open) return g_kb_header_accept_bg;
    if (g_profile_open) return g_profile_header_accept_bg;
    return g_header_accept_bg;
}

static void hide_header_flash() {
    lv_obj_t *cancel_bg = current_cancel_bg();
    lv_obj_t *accept_bg = current_accept_bg();
    if (cancel_bg) lv_obj_set_style_bg_opa(cancel_bg, LV_OPA_TRANSP, 0);
    if (accept_bg) lv_obj_set_style_bg_opa(accept_bg, LV_OPA_TRANSP, 0);
}

static void header_flash_timer_cb(lv_timer_t *timer) {
    (void)timer;
    hide_header_flash();
    g_header_flash_timer = nullptr;
}

static void trigger_header_flash(bool accept) {
    hide_header_flash();
    lv_obj_t *cancel_bg = current_cancel_bg();
    lv_obj_t *accept_bg = current_accept_bg();
    if (accept) {
        if (accept_bg) lv_obj_set_style_bg_opa(accept_bg, LV_OPA_COVER, 0);
    } else {
        if (cancel_bg) lv_obj_set_style_bg_opa(cancel_bg, LV_OPA_COVER, 0);
    }
    if (g_header_flash_timer) lv_timer_del(g_header_flash_timer);
    g_header_flash_timer = lv_timer_create(header_flash_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_header_flash_timer, 1);
}

static void pending_action_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_pending_action_timer = nullptr;
    g_pending_action = g_deferred_action;
    g_deferred_action = UiAlarmProfilesAction::NONE;
}

static void queue_action_after_flash(UiAlarmProfilesAction action) {
    g_deferred_action = action;
    if (g_pending_action_timer) lv_timer_del(g_pending_action_timer);
    g_pending_action_timer = lv_timer_create(pending_action_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_pending_action_timer, 1);
}

static void modal_close_timer_cb(lv_timer_t *timer) {
    (void)timer;
    ModalCloseAction action = g_modal_close_action;
    g_modal_close_action = ModalCloseAction::NONE;
    g_modal_close_timer = nullptr;

    switch (action) {
        case ModalCloseAction::PROFILE_CANCEL:
            close_profile_window(false);
            break;
        case ModalCloseAction::PROFILE_ACCEPT:
            close_profile_window(true);
            break;
        case ModalCloseAction::KB_CANCEL:
            close_kb_window(false);
            break;
        case ModalCloseAction::KB_ACCEPT:
            close_kb_window(true);
            break;
        case ModalCloseAction::NONE:
        default:
            break;
    }
}

static void queue_modal_close_after_flash(ModalCloseAction action) {
    g_modal_close_action = action;
    if (g_modal_close_timer) lv_timer_del(g_modal_close_timer);
    g_modal_close_timer = lv_timer_create(modal_close_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_modal_close_timer, 1);
}
// ── Header builder ─────────────────────────────────────────────────────────────

static void apply_header_base(lv_obj_t *screen, const char *title) {
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    lv_obj_t *header = lv_obj_create(screen);
    lv_obj_set_size(header, DISP_W, HEADER_H);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_pad_top(header, 2, 0);
    lv_obj_set_style_pad_left(header, 2, 0);
    lv_obj_set_style_pad_right(header, 2, 0);
    lv_obj_set_scrollable(header, false);

    lv_obj_t *cancel_bg = lv_obj_create(header);
    lv_obj_set_size(cancel_bg, 96, 24);
    lv_obj_align(cancel_bg, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(cancel_bg, lv_color_make(0xB0, 0x20, 0x20), 0);
    lv_obj_set_style_bg_opa(cancel_bg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(cancel_bg, 4, 0);
    lv_obj_set_style_border_width(cancel_bg, 0, 0);
    lv_obj_set_style_pad_all(cancel_bg, 0, 0);
    lv_obj_set_scrollable(cancel_bg, false);

    lv_obj_t *lbl_cancel = lv_label_create(cancel_bg);
    lv_label_set_text(lbl_cancel, "Cancel");
    lv_obj_set_style_text_font(lbl_cancel, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_cancel, lv_color_white(), 0);
    lv_obj_center(lbl_cancel);
    lv_obj_set_clickable(lbl_cancel, false);
    lv_obj_set_click_focusable(lbl_cancel, false);

    lv_obj_t *lbl_title = lv_label_create(header);
    lv_label_set_text(lbl_title, title);
    lv_obj_set_style_text_font(lbl_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_title, lv_color_white(), 0);
    lv_obj_align(lbl_title, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_clickable(lbl_title, false);
    lv_obj_set_click_focusable(lbl_title, false);

    lv_obj_t *accept_bg = lv_obj_create(header);
    lv_obj_set_size(accept_bg, 96, 24);
    lv_obj_align(accept_bg, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_set_style_bg_color(accept_bg, lv_color_make(0x00, 0x9A, 0x3A), 0);
    lv_obj_set_style_bg_opa(accept_bg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(accept_bg, 4, 0);
    lv_obj_set_style_border_width(accept_bg, 0, 0);
    lv_obj_set_style_pad_all(accept_bg, 0, 0);
    lv_obj_set_scrollable(accept_bg, false);

    lv_obj_t *lbl_accept = lv_label_create(accept_bg);
    lv_label_set_text(lbl_accept, "Accept");
    lv_obj_set_style_text_font(lbl_accept, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_accept, lv_color_white(), 0);
    lv_obj_center(lbl_accept);
    lv_obj_set_clickable(lbl_accept, false);
    lv_obj_set_click_focusable(lbl_accept, false);

    if (screen == g_screen) {
        g_header_cancel_bg = cancel_bg;
        g_header_accept_bg = accept_bg;
    } else if (screen == g_profile_screen) {
        g_profile_header_cancel_bg = cancel_bg;
        g_profile_header_accept_bg = accept_bg;
    } else if (screen == g_kb_screen) {
        g_kb_header_cancel_bg = cancel_bg;
        g_kb_header_accept_bg = accept_bg;
    }
}
// ── Row / column builders ─────────────────────────────────────────────────────

static lv_obj_t *create_row_shell(lv_obj_t *parent, int y) {
    lv_obj_t *widget = lv_obj_create(parent);
    lv_obj_set_size(widget, ROW_W, ROW_H);
    lv_obj_set_pos(widget, (COL_W - ROW_W) / 2, y);
    lv_obj_set_style_bg_color(widget, lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(widget, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(widget, 12, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(widget, lv_color_make(0x3A, 0x3A, 0x3A), LV_PART_MAIN);
    lv_obj_set_style_outline_width(widget, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(widget, false);

    lv_obj_set_style_border_width(widget, 3, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(widget, 1, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_opa(widget, LV_OPA_70, LV_PART_MAIN | LV_STATE_FOCUSED);

    return widget;
}

static void create_column(lv_obj_t *parent, int x, uint8_t slot) {
    lv_obj_t *col = lv_obj_create(parent);
    lv_obj_set_size(col, COL_W, CONTENT_H);
    lv_obj_set_pos(col, x, 0);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 0, 0);
    lv_obj_set_scrollable(col, false);

    // Title label (alarm name)
    lv_obj_t *title_label = lv_label_create(col);
    lv_label_set_text(title_label, "-");
    lv_obj_set_size(title_label, COL_W, TITLE_H);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(title_label, lv_color_make(0xD0, 0xD0, 0xD0), 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_clickable(title_label, false);
    lv_obj_set_click_focusable(title_label, false);
    g_title_labels[slot] = title_label;

    // Time row
    lv_obj_t *time_widget = create_row_shell(col, TIME_Y);
    lv_obj_t *time_label = lv_label_create(time_widget);
    lv_label_set_text(time_label, "--:--");
    lv_obj_set_style_text_font(time_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(time_label, lv_color_white(), 0);
    lv_obj_set_width(time_label, ROW_W - 8);
    lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(time_label);
    g_time_widgets[slot] = time_widget;
    g_time_labels[slot] = time_label;

    // Toggle row
    lv_obj_t *toggle_widget = create_row_shell(col, TOGGLE_Y);
    lv_obj_t *toggle_label = lv_label_create(toggle_widget);
    lv_label_set_text(toggle_label, "OFF");
    lv_obj_set_style_text_font(toggle_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(toggle_label, lv_color_white(), 0);
    lv_obj_set_width(toggle_label, ROW_W - 8);
    lv_obj_set_style_text_align(toggle_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(toggle_label);
    g_toggle_widgets[slot] = toggle_widget;
    g_toggle_labels[slot] = toggle_label;
}

static void create_level_dots(lv_obj_t *parent) {
    const int dot_h = 8;
    const int gap = 12;
    const int total_h = (LEVEL_COUNT * dot_h) + ((LEVEL_COUNT - 1) * gap);
    const int start_y = (CONTENT_H - total_h) / 2;

    for (uint8_t i = 0; i < LEVEL_COUNT; ++i) {
        lv_obj_t *dot = lv_obj_create(parent);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_set_pos(dot, 6, start_y + i * (dot_h + gap));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_border_width(dot, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(dot, 0, LV_PART_MAIN);
        lv_obj_set_scrollable(dot, false);
        g_level_dots[i] = dot;
    }
}
// ── Grid view: profile display ─────────────────────────────────────────────────

// Map cursor position (0-9) to profile index (0-4)
// Cursor 0-4 = time rows left to right, 5-9 = toggle rows left to right
static uint8_t cursor_profile() {
    return (g_cursor <= 4) ? g_cursor : (uint8_t)(g_cursor - 5);
}

static bool cursor_is_toggle() {
    return g_cursor >= 5;
}

static uint8_t window_start() {
    return (uint8_t)((cursor_profile() / VISIBLE_COLS) * VISIBLE_COLS);
}

static void update_focus() {
    const uint8_t start = window_start();
    const uint8_t cursor_p = cursor_profile();
    const bool cursor_tog = cursor_is_toggle();

    for (uint8_t i = 0; i < VISIBLE_COLS; ++i) {
        if (!g_time_widgets[i] || !g_toggle_widgets[i]) continue;
        const bool is_selected = ((uint8_t)(start + i) == cursor_p);
        if (is_selected && !cursor_tog) {
            lv_obj_add_state(g_time_widgets[i], LV_STATE_FOCUSED);
            lv_obj_clear_state(g_toggle_widgets[i], LV_STATE_FOCUSED);
        } else if (is_selected && cursor_tog) {
            lv_obj_clear_state(g_time_widgets[i], LV_STATE_FOCUSED);
            lv_obj_add_state(g_toggle_widgets[i], LV_STATE_FOCUSED);
        } else {
            lv_obj_clear_state(g_time_widgets[i], LV_STATE_FOCUSED);
            lv_obj_clear_state(g_toggle_widgets[i], LV_STATE_FOCUSED);
        }
    }

    for (uint8_t i = 0; i < LEVEL_COUNT; ++i) {
        if (!g_level_dots[i]) continue;
        lv_obj_set_style_bg_color(g_level_dots[i],
                                  (i == start / VISIBLE_COLS) ? lv_color_white() : lv_color_make(0x42, 0x42, 0x42),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(g_level_dots[i], LV_OPA_COVER, LV_PART_MAIN);
    }
}

static void update_widgets() {
    const AppSettings &settings = storage_manager_get();
    const uint8_t start = window_start();

    for (uint8_t slot = 0; slot < VISIBLE_COLS; ++slot) {
        const uint8_t idx = (uint8_t)(start + slot);
        if (!g_time_widgets[slot] || !g_toggle_widgets[slot] || !g_title_labels[slot] || !g_time_labels[slot] || !g_toggle_labels[slot]) continue;

        if (idx >= FIELD_COUNT) {
            lv_label_set_text(g_title_labels[slot], "");
            lv_label_set_text(g_time_labels[slot], "");
            lv_label_set_text(g_toggle_labels[slot], "");
            lv_obj_set_style_bg_opa(g_time_widgets[slot], LV_OPA_TRANSP, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(g_toggle_widgets[slot], LV_OPA_TRANSP, LV_PART_MAIN);
            continue;
        }

        lv_obj_set_style_bg_opa(g_time_widgets[slot], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(g_toggle_widgets[slot], LV_OPA_COVER, LV_PART_MAIN);

        // Title (alarm name)
        lv_label_set_text(g_title_labels[slot], settings.alarm_profiles[idx].name);

        // Time row
        char time_str[8];
        std::snprintf(time_str, sizeof(time_str), "%02u:%02u",
                      (unsigned)settings.alarm_profiles[idx].hour,
                      (unsigned)settings.alarm_profiles[idx].minute);
        lv_label_set_text(g_time_labels[slot], time_str);
        lv_obj_set_style_bg_color(g_time_widgets[slot], lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);

        // Toggle row
        lv_label_set_text(g_toggle_labels[slot], g_enabled[idx] ? "ON" : "OFF");
        lv_color_t toggle_color = g_enabled[idx] ? lv_color_make(0x00, 0x9A, 0x3A) : lv_color_make(0xB0, 0x20, 0x20);
        lv_obj_set_style_bg_color(g_toggle_widgets[slot], toggle_color, LV_PART_MAIN);
    }

    update_focus();
}

static void save_enabled_to_storage() {
    AppSettings &settings = storage_manager_get();
    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        settings.alarm_profiles[i].enabled = g_enabled[i];
    }
    storage_manager_save_alarm();
    alarm_manager_validate_and_arm();
}
// ── Profile editor ─────────────────────────────────────────────────────────────

static void render_profile() {
    if (!g_profile_screen) return;

    static const char *titles[3] = {"\nName", "\nHour", "\nMinute"};
    char value[ALARM_NAME_MAX + 4];

    for (uint8_t i = 0; i < 3; ++i) {
        lv_label_set_text(g_pf_titles[i], titles[i]);
        lv_obj_set_hidden(g_pf_arcs[i], i == 0);
        lv_obj_set_style_bg_color(g_pf_widgets[i], lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);

        if (i == 0) {
            lv_obj_set_style_text_font(g_pf_labels[i], &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(g_pf_labels[i], lv_color_make(0x6D, 0xC4, 0xFF), 0);
            lv_label_set_text(g_pf_labels[i], g_profile_edit.name);
        } else {
            const bool is_hour = (i == 1);
            lv_arc_set_range(g_pf_arcs[i], 0, is_hour ? 12 : 59);
            lv_arc_set_value(g_pf_arcs[i], is_hour ? (g_profile_edit.hour % 12) : g_profile_edit.minute);
            std::snprintf(value, sizeof(value), "%02u",
                          (unsigned)(is_hour ? g_profile_edit.hour : g_profile_edit.minute));
            lv_obj_set_style_text_font(g_pf_labels[i], &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(g_pf_labels[i], lv_color_white(), 0);
            lv_label_set_text(g_pf_labels[i], value);
        }

        // Ensure label is drawn on top of the arc
        lv_obj_move_foreground(g_pf_labels[i]);

        if (i == g_profile_sel) lv_obj_add_state(g_pf_widgets[i], LV_STATE_FOCUSED);
        else lv_obj_clear_state(g_pf_widgets[i], LV_STATE_FOCUSED);
    }
}

static void create_pf_column(lv_obj_t *parent, int x,
                             lv_obj_t **out_widget, lv_obj_t **out_arc,
                             lv_obj_t **out_title, lv_obj_t **out_label) {
    lv_obj_t *col = lv_obj_create(parent);
    lv_obj_set_size(col, COL_W, CONTENT_H);
    lv_obj_set_pos(col, x, 0);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 0, 0);
    lv_obj_set_scrollable(col, false);

    lv_obj_t *title_label = lv_label_create(col);
    lv_label_set_text(title_label, "-");
    lv_obj_set_size(title_label, COL_W, PF_TITLE_H);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(title_label, lv_color_make(0xD0, 0xD0, 0xD0), 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_clickable(title_label, false);
    lv_obj_set_click_focusable(title_label, false);

    lv_obj_t *widget = lv_obj_create(col);
    lv_obj_set_size(widget, PF_SHELL_W, PF_SHELL_H);
    lv_obj_set_pos(widget, (COL_W - PF_SHELL_W) / 2, PF_SHELL_Y);
    lv_obj_set_style_bg_color(widget, lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(widget, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(widget, 12, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(widget, lv_color_make(0x3A, 0x3A, 0x3A), LV_PART_MAIN);
    lv_obj_set_style_outline_width(widget, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(widget, false);

    lv_obj_set_style_border_width(widget, 3, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(widget, 1, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(widget, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_outline_opa(widget, LV_OPA_70, LV_PART_MAIN | LV_STATE_FOCUSED);

    // Arc created first so label sits on top
    lv_obj_t *arc = lv_arc_create(widget);
    lv_obj_set_size(arc, PF_SHELL_H - 10, PF_SHELL_H - 10);
    lv_obj_center(arc);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_mode(arc, LV_ARC_MODE_NORMAL);
    lv_obj_set_style_arc_width(arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_make(0x34, 0x34, 0x34), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_make(0x4D, 0xB1, 0xFF), LV_PART_INDICATOR);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_set_clickable(arc, false);
    lv_obj_set_scrollable(arc, false);

    // Label created after arc so it draws on top
    lv_obj_t *value_label = lv_label_create(widget);
    lv_label_set_text(value_label, "-");
    lv_obj_set_style_text_font(value_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(value_label, lv_color_white(), 0);
    lv_obj_set_width(value_label, PF_SHELL_W - 8);
    lv_obj_set_style_text_align(value_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(value_label);

    *out_widget = widget;
    *out_arc = arc;
    *out_title = title_label;
    *out_label = value_label;
}

static void build_profile_screen() {
    g_profile_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_profile_screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(g_profile_screen, 0, 0);
    lv_obj_set_style_border_width(g_profile_screen, 0, 0);
    lv_obj_set_scrollable(g_profile_screen, false);

    apply_header_base(g_profile_screen, "Edit Alarm");

    lv_obj_t *content = lv_obj_create(g_profile_screen);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_scrollable(content, false);

    for (uint8_t i = 0; i < 3; ++i) {
        create_pf_column(content, MAIN_COL_START_X + i * (COL_W + CONTENT_GAP_X),
                         &g_pf_widgets[i], &g_pf_arcs[i], &g_pf_titles[i], &g_pf_labels[i]);
        lv_label_set_long_mode(g_pf_labels[i], LV_LABEL_LONG_MODE_CLIP);
    }
}

static void open_profile_window(uint8_t idx) {
    g_profile_idx = idx;
    g_profile_sel = 0;
    g_profile_edit = storage_manager_get().alarm_profiles[idx];
    g_profile_open = true;
    render_profile();
    lv_screen_load(g_profile_screen);
}

static void close_profile_window(bool apply_changes) {
    hide_header_flash();
    if (apply_changes) {
        AppSettings &s = storage_manager_get();
        if (g_profile_edit.name[0] == '\0') {
            std::snprintf(g_profile_edit.name, sizeof(g_profile_edit.name), "Alarm %u", (unsigned)(g_profile_idx + 1));
        }
        s.alarm_profiles[g_profile_idx] = g_profile_edit;
        storage_manager_save_alarm();
        alarm_manager_validate_and_arm();
    }
    g_profile_open = false;
    // Keep cursor on the edited profile's time row
    g_cursor = g_profile_idx;
    lv_screen_load(g_screen);
    update_widgets();
}
// ── Keyboard ───────────────────────────────────────────────────────────────────

static char kb_key_char(uint8_t i) {
    if (i < 26) return (char)((g_kb_lower ? 'a' : 'A') + i);
    if (i < 36) return (char)('0' + (i - 26));
    return ' ';
}

static void render_kb() {
    if (!g_kb_screen) return;

    char text[ALARM_NAME_MAX + 4];
    std::snprintf(text, sizeof(text), "%s_", g_profile_edit.name);
    lv_label_set_text(g_kb_text_label, text);

    for (uint8_t i = 0; i < KB_KEY_COUNT; ++i) {
        char label[4];
        if (i == 36) std::snprintf(label, sizeof(label), "SP");
        else if (i == 37) std::snprintf(label, sizeof(label), "DEL");
        else if (i == 38) std::snprintf(label, sizeof(label), "%s", g_kb_lower ? "abc" : "ABC");
        else std::snprintf(label, sizeof(label), "%c", kb_key_char(i));
        lv_label_set_text(g_kb_key_labels[i], label);

        const bool focused = (i == g_kb_focus);
        lv_obj_set_style_bg_color(g_kb_keys[i],
                                  focused ? lv_color_make(0x00, 0x88, 0x36) : lv_color_make(0x24, 0x24, 0x24),
                                  LV_PART_MAIN);
        lv_obj_set_style_border_width(g_kb_keys[i], focused ? 2 : 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(g_kb_keys[i],
                                      focused ? lv_color_white() : lv_color_make(0x50, 0x50, 0x50),
                                      LV_PART_MAIN);
    }
}

static void kb_press_focused_key() {
    const size_t len = strlen(g_profile_edit.name);
    if (g_kb_focus == 37) {
        if (len > 0) g_profile_edit.name[len - 1] = '\0';
    } else if (g_kb_focus == 38) {
        g_kb_lower = !g_kb_lower;
    } else if (len < ALARM_NAME_MAX) {
        g_profile_edit.name[len] = kb_key_char(g_kb_focus);
        g_profile_edit.name[len + 1] = '\0';
    }
    render_kb();
}

static void build_kb_screen() {
    g_kb_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_kb_screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(g_kb_screen, 0, 0);
    lv_obj_set_style_border_width(g_kb_screen, 0, 0);
    lv_obj_set_scrollable(g_kb_screen, false);

    apply_header_base(g_kb_screen, "Alarm Name");

    lv_obj_t *content = lv_obj_create(g_kb_screen);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_scrollable(content, false);

    g_kb_text_label = lv_label_create(content);
    lv_obj_set_width(g_kb_text_label, DISP_W);
    lv_obj_set_style_text_font(g_kb_text_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(g_kb_text_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(g_kb_text_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(g_kb_text_label, 0, 0);

    const int gap = 1;
    const int key_w = (DISP_W - 8 - (gap * (KB_COLS - 1))) / KB_COLS;
    const int key_h = 22;
    const int top = 28;

    for (uint8_t i = 0; i < KB_KEY_COUNT; ++i) {
        lv_obj_t *key = lv_obj_create(content);
        lv_obj_set_size(key, key_w, key_h);
        lv_obj_set_pos(key, 4 + (i % KB_COLS) * (key_w + gap), top + (i / KB_COLS) * (key_h + gap));
        lv_obj_set_style_radius(key, 4, LV_PART_MAIN);
        lv_obj_set_style_pad_all(key, 0, LV_PART_MAIN);
        lv_obj_set_scrollable(key, false);

        lv_obj_t *lbl = lv_label_create(key);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
        lv_obj_center(lbl);

        g_kb_keys[i] = key;
        g_kb_key_labels[i] = lbl;
    }
}

static void open_kb_window() {
    copy_str(g_kb_backup, sizeof(g_kb_backup), g_profile_edit.name);
    g_kb_open = true;
    g_kb_focus = 0;
    g_kb_lower = false;
    render_kb();
    lv_screen_load(g_kb_screen);
}

static void close_kb_window(bool apply_changes) {
    hide_header_flash();
    if (!apply_changes) {
        copy_str(g_profile_edit.name, sizeof(g_profile_edit.name), g_kb_backup);
    }
    g_kb_open = false;
    render_profile();
    lv_screen_load(g_profile_screen);
}
// ── Main grid screen builder ───────────────────────────────────────────────────

static void build_main_screen() {
    g_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(g_screen, 0, 0);
    lv_obj_set_style_border_width(g_screen, 0, 0);
    lv_obj_set_scrollable(g_screen, false);

    apply_header_base(g_screen, "Alarm Profiles");

    lv_obj_t *content = lv_obj_create(g_screen);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_scrollable(content, false);

    create_level_dots(content);

    for (uint8_t i = 0; i < VISIBLE_COLS; ++i) {
        const int x = MAIN_COL_START_X + i * (COL_W + CONTENT_GAP_X);
        create_column(content, x, i);
    }

    update_widgets();
}

} // namespace

// ── Public API ─────────────────────────────────────────────────────────────────

void ui_alarm_profiles_init() {
    if (g_screen) return;

    build_main_screen();
    build_profile_screen();
    build_kb_screen();
}

lv_obj_t *ui_alarm_profiles_get_screen() {
    return g_screen;
}

void ui_alarm_profiles_on_enter() {
    const AppSettings &settings = storage_manager_get();
    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        g_enabled[i] = settings.alarm_profiles[i].enabled;
    }
    g_cursor = FIELD_COUNT; // Start on leftmost profile's on/off toggle
    g_profile_open = false;
    g_kb_open = false;
    hide_header_flash();
    update_widgets();
}

UiAlarmProfilesAction ui_alarm_profiles_handle_inputs(int32_t enc1_delta,
                                                       int32_t enc2_delta,
                                                       bool enc1_pressed,
                                                       bool enc2_pressed) {
    // ── Keyboard sub-screen ────────────────────────────────────────────────────
    if (g_kb_open) {
        if (g_modal_close_timer) {
            return UiAlarmProfilesAction::NONE;
        }
        if (enc1_pressed) {
            trigger_header_flash(false);
            queue_modal_close_after_flash(ModalCloseAction::KB_CANCEL);
            return UiAlarmProfilesAction::NONE;
        }
        if (enc2_pressed) {
            trigger_header_flash(true);
            queue_modal_close_after_flash(ModalCloseAction::KB_ACCEPT);
            return UiAlarmProfilesAction::NONE;
        }
        if (enc1_delta != 0) {
            int32_t next = ((int32_t)g_kb_focus + enc1_delta) % (int32_t)KB_KEY_COUNT;
            if (next < 0) next += KB_KEY_COUNT;
            g_kb_focus = (uint8_t)next;
            render_kb();
        }
        if (enc2_delta != 0) {
            kb_press_focused_key();
        }
        return UiAlarmProfilesAction::NONE;
    }

    // ── Profile editor sub-screen ──────────────────────────────────────────────
    if (g_profile_open) {
        if (g_modal_close_timer) {
            return UiAlarmProfilesAction::NONE;
        }
        if (enc1_pressed) {
            trigger_header_flash(false);
            queue_modal_close_after_flash(ModalCloseAction::PROFILE_CANCEL);
            return UiAlarmProfilesAction::NONE;
        }
        if (enc2_pressed) {
            trigger_header_flash(true);
            queue_modal_close_after_flash(ModalCloseAction::PROFILE_ACCEPT);
            return UiAlarmProfilesAction::NONE;
        }
        if (enc1_delta != 0) {
            int32_t next = ((int32_t)g_profile_sel + enc1_delta) % 3;
            if (next < 0) next += 3;
            g_profile_sel = (uint8_t)next;
        }
        if (enc2_delta != 0) {
            if (g_profile_sel == 0) {
                open_kb_window();
                return UiAlarmProfilesAction::NONE;
            }
            if (g_profile_sel == 1) g_profile_edit.hour = wrap_u8(g_profile_edit.hour, enc2_delta, 0, 23);
            else g_profile_edit.minute = wrap_u8(g_profile_edit.minute, enc2_delta, 0, 59);
        }
        if (enc1_delta != 0 || enc2_delta != 0) {
            render_profile();
        }
        return UiAlarmProfilesAction::NONE;
    }

    // ── Main grid view ─────────────────────────────────────────────────────────
    if (g_pending_action != UiAlarmProfilesAction::NONE) {
        UiAlarmProfilesAction out = g_pending_action;
        g_pending_action = UiAlarmProfilesAction::NONE;
        return out;
    }

    if (g_pending_action_timer) {
        return UiAlarmProfilesAction::NONE;
    }

    if (enc1_pressed) {
        trigger_header_flash(false);
        queue_action_after_flash(UiAlarmProfilesAction::CANCEL);
        return UiAlarmProfilesAction::NONE;
    }

    if (enc1_delta != 0) {
        // Clockwise: top row L→R, then bottom row R→L, then loop
        const int8_t direction = (enc1_delta > 0) ? 1 : -1;
        int32_t steps = (enc1_delta > 0) ? enc1_delta : -enc1_delta;
        while (steps-- > 0) {
            int16_t next = (int16_t)g_cursor + direction;
            if (next < 0) next = TOTAL_ITEMS - 1;
            if (next >= TOTAL_ITEMS) next = 0;
            g_cursor = (uint8_t)next;
        }
        update_widgets();
        return UiAlarmProfilesAction::NONE;
    }

    if (enc2_delta != 0) {
        // Right encoder rotate: activate focused item
        if (cursor_is_toggle()) {
            // CW = ON, CCW = OFF (in-memory only; saved on Accept)
            g_enabled[cursor_profile()] = (enc2_delta > 0);
        } else {
            open_profile_window(cursor_profile());
        }
        update_widgets();
        return UiAlarmProfilesAction::NONE;
    }

    if (enc2_pressed) {
        save_enabled_to_storage();
        trigger_header_flash(true);
        queue_action_after_flash(UiAlarmProfilesAction::ACCEPT);
        return UiAlarmProfilesAction::NONE;
    }

    update_widgets();
    return UiAlarmProfilesAction::NONE;
}