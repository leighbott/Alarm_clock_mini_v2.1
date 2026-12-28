#include "ui_nap_timer_menu.h"

#include "manager_rtc.h"
#include "manager_storage.h"

#include <cstdio>
#include <cstring>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
static constexpr int HEADER_H = 34;
static constexpr int CONTENT_Y = 36;
static constexpr int CONTENT_H = DISP_H - CONTENT_Y;

static constexpr int BAR_X = 8;
static constexpr int BAR_W = DISP_W - 2 * BAR_X;
static constexpr int BAR_H = 66;
static constexpr int BAR_Y = 14;

static constexpr int VALUE_BOX_W = 180;
static constexpr int VALUE_BOX_H = 52;

static constexpr int WAKE_AFTER_PREFIX_GAP = 8;
static constexpr int WAKE_BEFORE_AMPM_GAP = 6;

static constexpr uint8_t STEP_COUNT = 25;
static constexpr uint8_t DEFAULT_STEP_INDEX = 4; // 20 min
static constexpr uint16_t NAP_STEPS_MIN[STEP_COUNT] = {
    1, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60,
    70, 80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180,
};

static lv_obj_t *g_screen = nullptr;
static lv_obj_t *g_bar = nullptr;
static lv_obj_t *g_value_label = nullptr;
static lv_obj_t *g_wake_prefix_label = nullptr;
static lv_obj_t *g_wake_digit_labels[4] = {nullptr, nullptr, nullptr, nullptr}; // H10, H1, M10, M1
static lv_obj_t *g_wake_colon_label = nullptr;
static lv_obj_t *g_wake_ampm_label = nullptr;
static lv_obj_t *g_header_cancel_bg = nullptr;
static lv_obj_t *g_header_accept_bg = nullptr;
static lv_timer_t *g_header_flash_timer = nullptr;
static lv_timer_t *g_pending_action_timer = nullptr;
static UiNapTimerAction g_pending_action = UiNapTimerAction::NONE;
static UiNapTimerAction g_deferred_action = UiNapTimerAction::NONE;
static uint8_t g_selected_step = DEFAULT_STEP_INDEX;

static void hide_header_flash() {
    if (g_header_cancel_bg) lv_obj_set_style_bg_opa(g_header_cancel_bg, LV_OPA_TRANSP, 0);
    if (g_header_accept_bg) lv_obj_set_style_bg_opa(g_header_accept_bg, LV_OPA_TRANSP, 0);
}

static void header_flash_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_header_flash_timer = nullptr;
    hide_header_flash();
}

static void trigger_header_flash(bool accept) {
    hide_header_flash();
    if (accept) {
        if (g_header_accept_bg) lv_obj_set_style_bg_opa(g_header_accept_bg, LV_OPA_COVER, 0);
    } else {
        if (g_header_cancel_bg) lv_obj_set_style_bg_opa(g_header_cancel_bg, LV_OPA_COVER, 0);
    }
    if (g_header_flash_timer) lv_timer_del(g_header_flash_timer);
    g_header_flash_timer = lv_timer_create(header_flash_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_header_flash_timer, 1);
}

static void pending_action_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_pending_action_timer = nullptr;
    g_pending_action = g_deferred_action;
    g_deferred_action = UiNapTimerAction::NONE;
}

static void queue_action_after_flash(UiNapTimerAction action) {
    g_deferred_action = action;
    if (g_pending_action_timer) lv_timer_del(g_pending_action_timer);
    g_pending_action_timer = lv_timer_create(pending_action_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_pending_action_timer, 1);
}

static uint8_t step_index_for_minutes(uint16_t minutes) {
    for (uint8_t i = 0; i < STEP_COUNT; ++i) {
        if (NAP_STEPS_MIN[i] == minutes) return i;
    }
    return DEFAULT_STEP_INDEX;
}

static void set_wake_text(lv_obj_t *label, const char *text) {
    if (!label) return;
    const char *current = lv_label_get_text(label);
    if (!current || std::strcmp(current, text) != 0) {
        lv_label_set_text(label, text);
    }
}

static void update_wake_label() {
    if (!g_wake_ampm_label) return;

    const uint16_t minutes = NAP_STEPS_MIN[g_selected_step];
    const DateTime wake_time(rtc_manager_get_time().unixtime() + (uint32_t)minutes * 60U);
    uint8_t hour12 = wake_time.hour() % 12;
    if (hour12 == 0) hour12 = 12;
    const uint8_t minute = wake_time.minute();

    char hour_tens[2] = {'\0', '\0'};
    char hour_ones[2] = {(char)('0' + (hour12 % 10U)), '\0'};
    char min_tens[2] = {(char)('0' + (minute / 10U)), '\0'};
    char min_ones[2] = {(char)('0' + (minute % 10U)), '\0'};
    if (hour12 >= 10) hour_tens[0] = (char)('0' + (hour12 / 10U));

    set_wake_text(g_wake_digit_labels[0], hour_tens);
    set_wake_text(g_wake_digit_labels[1], hour_ones);
    set_wake_text(g_wake_digit_labels[2], min_tens);
    set_wake_text(g_wake_digit_labels[3], min_ones);
    set_wake_text(g_wake_ampm_label, (wake_time.hour() >= 12) ? "pm" : "am");
}

static void update_widgets() {
    if (g_bar) {
        lv_bar_set_value(g_bar, g_selected_step, LV_ANIM_OFF);
    }
    if (g_value_label) {
        const unsigned minutes = (unsigned)NAP_STEPS_MIN[g_selected_step];
        char text[24];
        if (minutes < 60U) {
            std::snprintf(text, sizeof(text), "%u min", minutes);
        } else if ((minutes % 60U) == 0U) {
            std::snprintf(text, sizeof(text), "%u hr", minutes / 60U);
        } else {
            std::snprintf(text, sizeof(text), "%u hr %u mins", minutes / 60U, minutes % 60U);
        }
        lv_label_set_text(g_value_label, text);
    }
    update_wake_label();
}

static lv_obj_t *apply_header_base(lv_obj_t *screen, const char *title) {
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

    if (title && title[0] != '\0') {
        lv_obj_t *lbl_title = lv_label_create(header);
        lv_label_set_text(lbl_title, title);
        lv_obj_set_style_text_font(lbl_title, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(lbl_title, lv_color_white(), 0);
        lv_obj_align(lbl_title, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_clickable(lbl_title, false);
        lv_obj_set_click_focusable(lbl_title, false);
    }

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
    lv_label_set_text(lbl_accept, "Start");
    lv_obj_set_style_text_font(lbl_accept, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_accept, lv_color_white(), 0);
    lv_obj_center(lbl_accept);
    lv_obj_set_clickable(lbl_accept, false);
    lv_obj_set_click_focusable(lbl_accept, false);

    g_header_cancel_bg = cancel_bg;
    g_header_accept_bg = accept_bg;
    return header;
}

static lv_obj_t *build_screen() {
    lv_obj_t *screen = lv_obj_create(nullptr);
    lv_obj_set_size(screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(screen, 0, 0);
    lv_obj_set_style_border_width(screen, 0, 0);
    lv_obj_set_scrollable(screen, false);

    lv_obj_t *header = apply_header_base(screen, nullptr);

    // Fixed-width slots for every digit and am/pm keep all anchors independent of glyph widths.
    auto style_wake_label = [](lv_obj_t *label) {
        lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_set_clickable(label, false);
        lv_obj_set_click_focusable(label, false);
    };

    g_wake_prefix_label = lv_label_create(header);
    lv_label_set_text(g_wake_prefix_label, "Wake at");
    style_wake_label(g_wake_prefix_label);

    for (uint8_t i = 0; i < 4; ++i) {
        g_wake_digit_labels[i] = lv_label_create(header);
        lv_label_set_text(g_wake_digit_labels[i], "0");
        style_wake_label(g_wake_digit_labels[i]);
        lv_label_set_long_mode(g_wake_digit_labels[i], LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_style_text_align(g_wake_digit_labels[i], LV_TEXT_ALIGN_CENTER, 0);
    }

    g_wake_colon_label = lv_label_create(header);
    lv_label_set_text(g_wake_colon_label, ":");
    style_wake_label(g_wake_colon_label);

    g_wake_ampm_label = lv_label_create(header);
    lv_label_set_text(g_wake_ampm_label, "am");
    style_wake_label(g_wake_ampm_label);
    lv_label_set_long_mode(g_wake_ampm_label, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_align(g_wake_ampm_label, LV_TEXT_ALIGN_LEFT, 0);

    lv_obj_update_layout(g_wake_prefix_label);
    const int32_t prefix_w = lv_obj_get_width(g_wake_prefix_label);

    // Widest single digit sets every digit slot width so no digit affects another's position.
    int32_t digit_w = 0;
    char digit_text[2] = {'0', '\0'};
    for (char c = '0'; c <= '9'; ++c) {
        digit_text[0] = c;
        lv_label_set_text(g_wake_digit_labels[0], digit_text);
        lv_obj_update_layout(g_wake_digit_labels[0]);
        const int32_t w = lv_obj_get_width(g_wake_digit_labels[0]);
        if (w > digit_w) digit_w = w;
    }
    digit_w += 1; // guard against advance rounding between adjacent slots
    for (uint8_t i = 0; i < 4; ++i) {
        lv_label_set_text(g_wake_digit_labels[i], "0");
        lv_obj_set_width(g_wake_digit_labels[i], digit_w);
    }

    lv_obj_update_layout(g_wake_colon_label);
    const int32_t colon_w = lv_obj_get_width(g_wake_colon_label);

    lv_label_set_text(g_wake_ampm_label, "pm");
    lv_obj_update_layout(g_wake_ampm_label);
    int32_t ampm_w = lv_obj_get_width(g_wake_ampm_label);
    lv_label_set_text(g_wake_ampm_label, "am");
    lv_obj_update_layout(g_wake_ampm_label);
    const int32_t am_width = lv_obj_get_width(g_wake_ampm_label);
    if (am_width > ampm_w) ampm_w = am_width;
    lv_obj_set_width(g_wake_ampm_label, ampm_w);

    // Center the longest layout ("Wake at" + 2 hour digits + colon + 2 min digits + am/pm).
    const int32_t time_block_w = 4 * digit_w + colon_w + WAKE_BEFORE_AMPM_GAP + ampm_w;
    const int32_t group_x = (DISP_W - (prefix_w + WAKE_AFTER_PREFIX_GAP + time_block_w)) / 2;

    lv_obj_align(g_wake_prefix_label, LV_ALIGN_LEFT_MID, group_x, 0);
    int32_t x = group_x + prefix_w + WAKE_AFTER_PREFIX_GAP;
    lv_obj_align(g_wake_digit_labels[0], LV_ALIGN_LEFT_MID, x, 0);
    x += digit_w;
    lv_obj_align(g_wake_digit_labels[1], LV_ALIGN_LEFT_MID, x, 0);
    x += digit_w;
    lv_obj_align(g_wake_colon_label, LV_ALIGN_LEFT_MID, x, 0);
    x += colon_w;
    lv_obj_align(g_wake_digit_labels[2], LV_ALIGN_LEFT_MID, x, 0);
    x += digit_w;
    lv_obj_align(g_wake_digit_labels[3], LV_ALIGN_LEFT_MID, x, 0);
    x += digit_w + WAKE_BEFORE_AMPM_GAP;
    lv_obj_align(g_wake_ampm_label, LV_ALIGN_LEFT_MID, x, 0);

    lv_obj_t *content = lv_obj_create(screen);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_scrollable(content, false);

    g_bar = lv_bar_create(content);
    lv_obj_set_size(g_bar, BAR_W, BAR_H);
    lv_obj_set_pos(g_bar, BAR_X, BAR_Y);
    lv_bar_set_orientation(g_bar, LV_BAR_ORIENTATION_HORIZONTAL);
    lv_bar_set_range(g_bar, 0, STEP_COUNT - 1);
    lv_bar_set_mode(g_bar, LV_BAR_MODE_NORMAL);
    lv_obj_set_style_bg_color(g_bar, lv_color_make(0x22, 0x22, 0x22), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(g_bar, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(g_bar, lv_color_make(0x66, 0x66, 0x66), LV_PART_MAIN);
    lv_obj_set_style_radius(g_bar, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_all(g_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(g_bar, lv_color_make(0x4D, 0xB1, 0xFF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(g_bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(g_bar, 6, LV_PART_INDICATOR);
    lv_obj_set_scrollable(g_bar, false);
    lv_obj_set_clickable(g_bar, false);

    // Created after the bar as a sibling so its opaque background covers the fill.
    lv_obj_t *box = lv_obj_create(content);
    lv_obj_set_size(box, VALUE_BOX_W, VALUE_BOX_H);
    lv_obj_align_to(box, g_bar, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(box, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(box, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(box, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(box, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(box, false);
    lv_obj_set_clickable(box, false);

    g_value_label = lv_label_create(box);
    lv_label_set_text(g_value_label, "20 min");
    lv_obj_set_style_text_font(g_value_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(g_value_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(g_value_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g_value_label);
    lv_obj_set_clickable(g_value_label, false);
    lv_obj_set_click_focusable(g_value_label, false);

    update_widgets();
    return screen;
}

} // namespace

void ui_nap_timer_init() {
    if (g_screen) return;
    g_screen = build_screen();
}

lv_obj_t *ui_nap_timer_get_screen() {
    return g_screen;
}

void ui_nap_timer_on_enter() {
    if (g_header_flash_timer) {
        lv_timer_del(g_header_flash_timer);
        g_header_flash_timer = nullptr;
    }
    if (g_pending_action_timer) {
        lv_timer_del(g_pending_action_timer);
        g_pending_action_timer = nullptr;
    }
    g_pending_action = UiNapTimerAction::NONE;
    g_deferred_action = UiNapTimerAction::NONE;
    hide_header_flash();

    g_selected_step = step_index_for_minutes(storage_manager_get().nap_duration_min);
    update_widgets();
}

uint16_t ui_nap_timer_get_duration_min() {
    return NAP_STEPS_MIN[g_selected_step];
}

UiNapTimerAction ui_nap_timer_handle_inputs(int32_t enc1_delta,
                                            int32_t enc2_delta,
                                            bool enc1_pressed,
                                            bool enc2_pressed) {
    (void)enc2_delta; // Right encoder does not adjust the nap duration.

    if (g_pending_action != UiNapTimerAction::NONE) {
        UiNapTimerAction out = g_pending_action;
        g_pending_action = UiNapTimerAction::NONE;
        return out;
    }

    if (g_pending_action_timer) {
        return UiNapTimerAction::NONE;
    }

    if (enc1_pressed) {
        trigger_header_flash(false);
        queue_action_after_flash(UiNapTimerAction::CANCEL);
        return UiNapTimerAction::NONE;
    }

    if (enc2_pressed) {
        trigger_header_flash(true);
        queue_action_after_flash(UiNapTimerAction::ACCEPT);
        return UiNapTimerAction::NONE;
    }

    if (enc1_delta != 0) {
        int32_t next = (int32_t)g_selected_step + enc1_delta;
        if (next < 0) next = 0;
        if (next >= STEP_COUNT) next = STEP_COUNT - 1;
        g_selected_step = (uint8_t)next;
        update_widgets();
    }

    update_wake_label();
    return UiNapTimerAction::NONE;
}