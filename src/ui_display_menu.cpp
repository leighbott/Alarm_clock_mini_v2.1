#include "ui_display_menu.h"

#include "manager_brightness.h"
#include "manager_led.h"
#include "manager_storage.h"
#include "manager_tap.h"

#include <cstdio>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
static constexpr int HEADER_H = 34;
static constexpr int CONTENT_Y = 36;
static constexpr int CONTENT_H = DISP_H - CONTENT_Y;
static constexpr uint8_t FIELD_COUNT = 13;
static constexpr uint8_t VISIBLE_COLS = 5;
static constexpr uint8_t LEVEL_COUNT = (FIELD_COUNT + VISIBLE_COLS - 1) / VISIBLE_COLS;
static constexpr int PAGE_DOT_W = 16;
static constexpr int CONTENT_PAD_X = 6;
static constexpr int CONTENT_GAP_X = 4;
static constexpr int MAIN_COL_START_X = CONTENT_PAD_X + PAGE_DOT_W;
static constexpr int MAIN_COL_AVAILABLE_W = DISP_W - MAIN_COL_START_X - CONTENT_PAD_X;
static constexpr int COL_W = (MAIN_COL_AVAILABLE_W - ((VISIBLE_COLS - 1) * CONTENT_GAP_X)) / VISIBLE_COLS;
static constexpr int TITLE_H = 34;
static constexpr int VALUE_W = 75;
static constexpr int VALUE_H = 68;
static constexpr int VALUE_Y = 36;

static constexpr uint32_t PREVIEW_TIMEOUT_MS = 2000;
static constexpr int SWATCH_SIZE = 28;
static constexpr uint8_t AUTO_OFF_OPTION_COUNT = 12;
static const uint16_t AUTO_OFF_OPTIONS[AUTO_OFF_OPTION_COUNT] = {
    1, 10, 20, 30, 40, 50, 60, 120, 180, 240, 300, 360
};

static lv_obj_t *g_screen = nullptr;
static lv_obj_t *g_header_cancel_bg = nullptr;
static lv_obj_t *g_header_accept_bg = nullptr;
static lv_timer_t *g_header_flash_timer = nullptr;
static lv_timer_t *g_pending_action_timer = nullptr;
static UiDisplayAction g_pending_action = UiDisplayAction::NONE;
static UiDisplayAction g_deferred_action = UiDisplayAction::NONE;

static lv_obj_t *g_value_widgets[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_title_labels[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_value_labels[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_value_arcs[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_value_swatches[VISIBLE_COLS] = {nullptr};
static lv_obj_t *g_level_dots[LEVEL_COUNT] = {nullptr};

// LED baseline captured on entry, restored on CANCEL (the LED colour submenu edits live).
static bool g_base_front_on = false;
static uint8_t g_base_front_brightness = 0;
static uint16_t g_base_front_hue = 0;
static uint8_t g_base_front_sat = 100;
static bool g_base_back_on = false;
static uint8_t g_base_back_brightness = 0;
static uint16_t g_base_back_hue = 0;
static uint8_t g_base_back_sat = 100;

static lv_timer_t *g_realtime_preview_timer = nullptr;
static bool g_preview_active = false;

static uint8_t g_window_start = 0;

static UiDisplayState g_state = {false, 50, true, 78, 2500, 2000, 10, true, 15, 200, UiDisplayField::AUTO_BRIGHTNESS};

static void hide_header_flash() {
    if (g_header_cancel_bg) lv_obj_set_style_bg_opa(g_header_cancel_bg, LV_OPA_TRANSP, 0);
    if (g_header_accept_bg) lv_obj_set_style_bg_opa(g_header_accept_bg, LV_OPA_TRANSP, 0);
}

static void header_flash_timer_cb(lv_timer_t *timer) {
    (void)timer;
    hide_header_flash();
    g_header_flash_timer = nullptr;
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
    g_deferred_action = UiDisplayAction::NONE;
}

static void queue_action_after_flash(UiDisplayAction action) {
    g_deferred_action = action;
    if (g_pending_action_timer) lv_timer_del(g_pending_action_timer);
    g_pending_action_timer = lv_timer_create(pending_action_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_pending_action_timer, 1);
}

static uint8_t selected_index() {
    return (uint8_t)g_state.selected_field;
}

static constexpr uint8_t MANUAL_MIN_PERCENT = 0;
static constexpr uint8_t BOOST_MIN_PERCENT = 1;

static uint8_t raw_to_percent(uint8_t raw_value) {
    if (raw_value == 0) return 0;
    if (raw_value == 1) return 1;

    const int scaled = (int)((raw_value * 100U + 127U) / 255U);
    if (scaled < 1) return 1;
    if (scaled > 100) return 100;
    return (uint8_t)scaled;
}

static uint8_t percent_to_raw(uint8_t percent_value) {
    if (percent_value == 0) return 0;
    if (percent_value == 1) return 1;

    const int scaled = (int)((percent_value * 255U + 50U) / 100U);
    if (scaled < 1) return 1;
    if (scaled > 255) return 255;
    return (uint8_t)scaled;
}

static void clamp_state() {
    if (g_state.manual_brightness_percent < MANUAL_MIN_PERCENT) {
        g_state.manual_brightness_percent = MANUAL_MIN_PERCENT;
    }
    if (g_state.boost_brightness_percent < BOOST_MIN_PERCENT) {
        g_state.boost_brightness_percent = BOOST_MIN_PERCENT;
    }
    if (g_state.manual_brightness_percent > 100) g_state.manual_brightness_percent = 100;
    if (g_state.boost_brightness_percent > 100) g_state.boost_brightness_percent = 100;
    if (g_state.ldr_max_raw > 4095) g_state.ldr_max_raw = 4095;
    if (g_state.boost_duration_ms < 500) g_state.boost_duration_ms = 500;
    if (g_state.boost_duration_ms > 10000) g_state.boost_duration_ms = 10000;
    if (g_state.tap_sensitivity < 1) g_state.tap_sensitivity = 1;
    if (g_state.tap_sensitivity > 20) g_state.tap_sensitivity = 20;
    if (g_state.tap_debounce_ms < 50) g_state.tap_debounce_ms = 50;
    if (g_state.tap_debounce_ms > 500) g_state.tap_debounce_ms = 500;

    // Boost may never sit below manual brightness; it follows manual upward if needed.
    if (g_state.boost_brightness_percent < g_state.manual_brightness_percent) {
        g_state.boost_brightness_percent = g_state.manual_brightness_percent;
    }
}

static const char *field_title(uint8_t idx) {
    static const char *titles[FIELD_COUNT] = {
        "Auto\nBrightness", "Min Auto\nBrightness", "Manual\nBrightness", "Display\nBoost", "Auto Br.\nThreshold", "Boost\nDuration",
        "Home\nPage", "Front\nLED", "Rear\nLED", "Auto\nLED Off",
        "Tap to\nBoost", "Tap\nSensitivity", "Tap\nDebounce"
    };
    return titles[idx];
}

static bool field_uses_arc(UiDisplayField field) {
    return field == UiDisplayField::MANUAL_BRIGHTNESS || field == UiDisplayField::DISPLAY_BOOST;
}

static uint8_t current_level() {
    return (uint8_t)(selected_index() / VISIBLE_COLS);
}

static void update_window_for_selection() {
    g_window_start = (uint8_t)(current_level() * VISIBLE_COLS);
}

static void update_level_dots() {
    const uint8_t active = current_level();
    for (uint8_t i = 0; i < LEVEL_COUNT; ++i) {
        if (!g_level_dots[i]) continue;
        lv_obj_set_style_bg_color(g_level_dots[i],
                                  (i == active) ? lv_color_white() : lv_color_make(0x42, 0x42, 0x42),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(g_level_dots[i], LV_OPA_COVER, LV_PART_MAIN);
    }
}

static void update_focus() {
    const uint8_t sel = selected_index();
    for (uint8_t i = 0; i < VISIBLE_COLS; ++i) {
        if (!g_value_widgets[i]) continue;
        const uint8_t idx = (uint8_t)(g_window_start + i);
        if (idx == sel) lv_obj_add_state(g_value_widgets[i], LV_STATE_FOCUSED);
        else lv_obj_clear_state(g_value_widgets[i], LV_STATE_FOCUSED);
    }
    update_level_dots();
}

static void stop_realtime_preview();

static void realtime_preview_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_realtime_preview_timer = nullptr;
    stop_realtime_preview();
}

static void restart_realtime_preview_timer() {
    if (g_realtime_preview_timer) {
        lv_timer_reset(g_realtime_preview_timer);
        return;
    }
    g_realtime_preview_timer = lv_timer_create(realtime_preview_timer_cb, PREVIEW_TIMEOUT_MS, nullptr);
    lv_timer_set_repeat_count(g_realtime_preview_timer, 1);
}

static void apply_manual_display_preview() {
    g_preview_active = true;
    brightness_manager_set_preview_override(percent_to_raw(g_state.manual_brightness_percent));
    restart_realtime_preview_timer();
}

static void stop_realtime_preview() {
    if (g_realtime_preview_timer) {
        lv_timer_del(g_realtime_preview_timer);
        g_realtime_preview_timer = nullptr;
    }

    if (!g_preview_active) return;

    brightness_manager_clear_preview_override();
    g_preview_active = false;
}

static bool field_is_led(UiDisplayField field) {
    return field == UiDisplayField::FRONT_LED || field == UiDisplayField::REAR_LED;
}

static void update_widgets() {
    clamp_state();
    update_window_for_selection();

    for (uint8_t slot = 0; slot < VISIBLE_COLS; ++slot) {
        const uint8_t idx = (uint8_t)(g_window_start + slot);
        if (!g_value_widgets[slot] || !g_title_labels[slot] || !g_value_labels[slot] || !g_value_arcs[slot]) continue;

        if (idx >= FIELD_COUNT) {
            lv_obj_set_hidden(g_value_widgets[slot], true);
            lv_obj_set_hidden(g_title_labels[slot], true);
            lv_obj_set_hidden(g_value_labels[slot], true);
            lv_obj_set_hidden(g_value_arcs[slot], true);
            if (g_value_swatches[slot]) lv_obj_set_hidden(g_value_swatches[slot], true);
            lv_label_set_text(g_title_labels[slot], "");
            lv_label_set_text(g_value_labels[slot], "");
            continue;
        }

        lv_obj_set_hidden(g_value_widgets[slot], false);
        lv_obj_set_hidden(g_title_labels[slot], false);
        lv_obj_set_hidden(g_value_labels[slot], false);
        lv_obj_set_hidden(g_value_arcs[slot], false);
        lv_label_set_text(g_title_labels[slot], field_title(idx));

        const UiDisplayField field = (UiDisplayField)idx;
        const bool use_arc = field_uses_arc(field);
        lv_obj_set_hidden(g_value_arcs[slot], !use_arc);
        if (g_value_swatches[slot]) lv_obj_set_hidden(g_value_swatches[slot], !field_is_led(field));

        lv_obj_set_style_bg_color(g_value_widgets[slot], lv_color_make(0x16, 0x16, 0x16), LV_PART_MAIN);

        char value[20];
        if (use_arc) {
            const uint8_t pct = (field == UiDisplayField::MANUAL_BRIGHTNESS)
                                    ? g_state.manual_brightness_percent
                                    : g_state.boost_brightness_percent;
            lv_arc_set_range(g_value_arcs[slot], 0, 100);
            lv_arc_set_rotation(g_value_arcs[slot], 270);
            lv_arc_set_value(g_value_arcs[slot], pct);
            std::snprintf(value, sizeof(value), "%u", (unsigned)pct);
            lv_obj_set_style_text_font(g_value_labels[slot], &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(g_value_labels[slot], lv_color_white(), 0);
            lv_label_set_text(g_value_labels[slot], value);
        } else {
            switch (field) {
                case UiDisplayField::MIN_BRIGHTNESS:
                    std::snprintf(value, sizeof(value), "%s", g_state.min_brightness_off ? "OFF" : "LOW");
                    break;
                case UiDisplayField::AUTO_BRIGHTNESS:
                    std::snprintf(value, sizeof(value), "%s", g_state.auto_brightness ? "ON" : "OFF");
                    lv_obj_set_style_bg_color(g_value_widgets[slot],
                                              g_state.auto_brightness ? lv_color_make(0x00, 0x9A, 0x3A)
                                                                      : lv_color_make(0xB0, 0x20, 0x20),
                                              LV_PART_MAIN);
                    break;
                case UiDisplayField::LDR_MAX_RAW:
                    std::snprintf(value, sizeof(value), "%u", (unsigned)g_state.ldr_max_raw);
                    break;
                case UiDisplayField::BOOST_DURATION:
                    std::snprintf(value, sizeof(value), "%u\nsec", (unsigned)(g_state.boost_duration_ms / 1000U));
                    break;
                case UiDisplayField::FRONT_LED:
                case UiDisplayField::REAR_LED:
                    value[0] = '\0'; // shown as a colour swatch instead of text
                    if (g_value_swatches[slot]) {
                        const bool front = (field == UiDisplayField::FRONT_LED);
                        const uint16_t hue = front ? led_manager_get_hue_front() : led_manager_get_hue_back();
                        const uint8_t sat = front ? led_manager_get_sat_front() : led_manager_get_sat_back();
                        lv_obj_set_style_bg_color(g_value_swatches[slot], lv_color_hsv_to_rgb(hue, sat, 100), 0);
                    }
                    break;
                case UiDisplayField::HOME_PAGE:
                    std::snprintf(value, sizeof(value), "Edit");
                    break;
                case UiDisplayField::AUTO_LED_OFF: {
                    const uint16_t minutes = g_state.auto_led_off_min;
                    if (minutes == 1) {
                        std::snprintf(value, sizeof(value), "10\nsec");
                    } else if (minutes < 60 || (minutes % 60) != 0) {
                        std::snprintf(value, sizeof(value), "%u\nmin", (unsigned)minutes);
                    } else {
                        std::snprintf(value, sizeof(value), "%u\nhr", (unsigned)(minutes / 60));
                    }
                    break;
                }
                case UiDisplayField::TAP_BOOST:
                    std::snprintf(value, sizeof(value), "%s", g_state.tap_boost_enabled ? "ON" : "OFF");
                    lv_obj_set_style_bg_color(g_value_widgets[slot],
                                              g_state.tap_boost_enabled ? lv_color_make(0x00, 0x9A, 0x3A)
                                                                        : lv_color_make(0xB0, 0x20, 0x20),
                                              LV_PART_MAIN);
                    break;
                case UiDisplayField::TAP_SENSITIVITY:
                    std::snprintf(value, sizeof(value), "%u", (unsigned)g_state.tap_sensitivity);
                    break;
                case UiDisplayField::TAP_DEBOUNCE:
                    std::snprintf(value, sizeof(value), "%u\nms", (unsigned)g_state.tap_debounce_ms);
                    break;
                default:
                    value[0] = '\0';
                    break;
            }
            lv_obj_set_style_text_font(g_value_labels[slot], &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(g_value_labels[slot], lv_color_white(), 0);
            lv_label_set_text(g_value_labels[slot], value);
        }
    }

    update_focus();
}

static void save_state_to_storage() {
    AppSettings &settings = storage_manager_get();
    settings.min_brightness_off = g_state.min_brightness_off;
    settings.manual_brightness = percent_to_raw(g_state.manual_brightness_percent);
    settings.auto_brightness = g_state.auto_brightness;
    settings.boost_brightness = percent_to_raw(g_state.boost_brightness_percent);
    settings.ldr_max_raw = (float)g_state.ldr_max_raw;
    settings.boost_duration_ms = g_state.boost_duration_ms;
    settings.auto_led_off_min = g_state.auto_led_off_min;
    settings.tap_boost_enabled = g_state.tap_boost_enabled;
    settings.tap_sensitivity = g_state.tap_sensitivity;
    settings.tap_debounce_ms = g_state.tap_debounce_ms;
    storage_manager_save_display();
    tap_manager_apply_settings();

    // LED colours are edited live in the LED colour submenu; persist what is currently applied.
    settings.led1_hue = led_manager_get_hue_front();
    settings.led1_sat = led_manager_get_sat_front();
    settings.led2_hue = led_manager_get_hue_back();
    settings.led2_sat = led_manager_get_sat_back();
    storage_manager_save_leds();
}

static void adjust_selected_field(int32_t delta) {
    if (delta == 0) return;

    const uint8_t magnitude = (uint8_t)((delta > 0) ? delta : -delta);

    switch (g_state.selected_field) {
        case UiDisplayField::MIN_BRIGHTNESS:
            g_state.min_brightness_off = delta < 0;
            break;

        case UiDisplayField::MANUAL_BRIGHTNESS:
            if (delta > 0) {
                if (g_state.manual_brightness_percent < 1) {
                    g_state.manual_brightness_percent = 1;
                } else {
                    uint16_t next = (uint16_t)g_state.manual_brightness_percent + (uint16_t)(magnitude * 5U);
                    g_state.manual_brightness_percent = (next > 100) ? 100 : (uint8_t)next;
                }
            } else {
                if (g_state.manual_brightness_percent > 1 && g_state.manual_brightness_percent <= 5) {
                    g_state.manual_brightness_percent = 1;
                } else if (g_state.manual_brightness_percent == 1) {
                    g_state.manual_brightness_percent = 0;
                } else {
                    int16_t next = (int16_t)g_state.manual_brightness_percent - (int16_t)(magnitude * 5U);
                    g_state.manual_brightness_percent = (next < MANUAL_MIN_PERCENT) ? MANUAL_MIN_PERCENT : (uint8_t)next;
                }
            }
            if (g_state.manual_brightness_percent > 1) {
                g_state.manual_brightness_percent = (uint8_t)((g_state.manual_brightness_percent / 5U) * 5U);
                if (g_state.manual_brightness_percent < 5) g_state.manual_brightness_percent = 5;
            }
            apply_manual_display_preview();
            break;

        case UiDisplayField::AUTO_BRIGHTNESS:
            g_state.auto_brightness = delta > 0;
            break;

        case UiDisplayField::DISPLAY_BOOST: {
            const uint8_t boost_floor = (BOOST_MIN_PERCENT > g_state.manual_brightness_percent)
                                            ? BOOST_MIN_PERCENT
                                            : g_state.manual_brightness_percent;
            if (delta > 0) {
                if (g_state.boost_brightness_percent < boost_floor) {
                    g_state.boost_brightness_percent = boost_floor;
                } else {
                    uint16_t next = (uint16_t)g_state.boost_brightness_percent + (uint16_t)(magnitude * 5U);
                    g_state.boost_brightness_percent = (next > 100) ? 100 : (uint8_t)next;
                }
            } else {
                if (g_state.boost_brightness_percent > boost_floor &&
                    g_state.boost_brightness_percent <= (uint8_t)(boost_floor + 4)) {
                    g_state.boost_brightness_percent = boost_floor;
                } else {
                    int16_t next = (int16_t)g_state.boost_brightness_percent - (int16_t)(magnitude * 5U);
                    g_state.boost_brightness_percent = (next < boost_floor) ? boost_floor : (uint8_t)next;
                }
            }
            if (g_state.boost_brightness_percent > boost_floor) {
                g_state.boost_brightness_percent = (uint8_t)((g_state.boost_brightness_percent / 5U) * 5U);
                if (g_state.boost_brightness_percent < boost_floor) {
                    g_state.boost_brightness_percent = boost_floor;
                }
            }
            break;
        }

        case UiDisplayField::LDR_MAX_RAW: {
            const int16_t step = 25;
            int32_t next = (int32_t)g_state.ldr_max_raw + ((delta > 0) ? (int32_t)(step * magnitude)
                                                                         : -(int32_t)(step * magnitude));
            if (next < 0) next = 0;
            if (next > 4095) next = 4095;
            g_state.ldr_max_raw = (uint16_t)next;
            break;
        }

        case UiDisplayField::FRONT_LED:
        case UiDisplayField::REAR_LED:
        case UiDisplayField::HOME_PAGE:
            break; // handled by the caller (opens a submenu)

        case UiDisplayField::AUTO_LED_OFF: {
            int32_t option_index = 0;
            for (uint8_t i = 0; i < AUTO_OFF_OPTION_COUNT; ++i) {
                if (AUTO_OFF_OPTIONS[i] == g_state.auto_led_off_min) {
                    option_index = i;
                    break;
                }
            }
            option_index += (delta > 0) ? (int32_t)(magnitude) : -(int32_t)(magnitude);
            if (option_index < 0) option_index = 0;
            if (option_index >= AUTO_OFF_OPTION_COUNT) option_index = AUTO_OFF_OPTION_COUNT - 1;
            g_state.auto_led_off_min = AUTO_OFF_OPTIONS[(uint8_t)option_index];
            break;
        }

        case UiDisplayField::BOOST_DURATION: {
            const int16_t step = 1000;
            int32_t next = (int32_t)g_state.boost_duration_ms + ((delta > 0) ? (int32_t)(step * magnitude)
                                                                              : -(int32_t)(step * magnitude));
            if (next < 500) next = 500;
            if (next > 10000) next = 10000;
            g_state.boost_duration_ms = (uint16_t)next;
            break;
        }

        case UiDisplayField::TAP_BOOST:
            g_state.tap_boost_enabled = (delta > 0);
            break;

        case UiDisplayField::TAP_SENSITIVITY: {
            int32_t next = (int32_t)g_state.tap_sensitivity + (delta > 0 ? (int32_t)magnitude : -(int32_t)magnitude);
            if (next < 1) next = 1;
            if (next > 20) next = 20;
            g_state.tap_sensitivity = (uint8_t)next;
            break;
        }

        case UiDisplayField::TAP_DEBOUNCE: {
            int32_t next = (int32_t)g_state.tap_debounce_ms + ((delta > 0) ? (int32_t)(25 * magnitude)
                                                                           : -(int32_t)(25 * magnitude));
            if (next < 50) next = 50;
            if (next > 500) next = 500;
            g_state.tap_debounce_ms = (uint16_t)next;
            break;
        }
    }

    clamp_state();
}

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
    lv_label_set_text(lbl_accept, "Save");
    lv_obj_set_style_text_font(lbl_accept, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_accept, lv_color_white(), 0);
    lv_obj_center(lbl_accept);
    lv_obj_set_clickable(lbl_accept, false);
    lv_obj_set_click_focusable(lbl_accept, false);

    g_header_cancel_bg = cancel_bg;
    g_header_accept_bg = accept_bg;
}

static lv_obj_t *create_value_shell(lv_obj_t *parent, int x) {
    lv_obj_t *widget = lv_obj_create(parent);
    lv_obj_set_size(widget, VALUE_W, VALUE_H);
    lv_obj_set_pos(widget, x + ((COL_W - VALUE_W) / 2), VALUE_Y);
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

    lv_obj_t *title_label = lv_label_create(col);
    lv_label_set_text(title_label, "-");
    lv_obj_set_size(title_label, COL_W, TITLE_H);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(title_label, lv_color_make(0xD0, 0xD0, 0xD0), 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_clickable(title_label, false);
    lv_obj_set_click_focusable(title_label, false);

    lv_obj_t *widget = create_value_shell(col, 0);

    lv_obj_t *arc = lv_arc_create(widget);
    lv_obj_set_size(arc, 58, 58);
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

    lv_obj_t *swatch = lv_obj_create(widget);
    lv_obj_set_size(swatch, SWATCH_SIZE, SWATCH_SIZE);
    lv_obj_set_style_radius(swatch, SWATCH_SIZE / 2, 0);
    lv_obj_set_style_border_width(swatch, 1, 0);
    lv_obj_set_style_border_color(swatch, lv_color_white(), 0);
    lv_obj_set_style_pad_all(swatch, 0, 0);
    lv_obj_set_scrollable(swatch, false);
    lv_obj_center(swatch);
    lv_obj_set_clickable(swatch, false);
    lv_obj_set_click_focusable(swatch, false);
    lv_obj_set_hidden(swatch, true);

    lv_obj_t *value_label = lv_label_create(widget);
    lv_label_set_text(value_label, "-");
    lv_obj_set_style_text_font(value_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(value_label, lv_color_white(), 0);
    lv_obj_set_width(value_label, VALUE_W - 8);
    lv_obj_set_style_text_align(value_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(value_label);

    g_value_widgets[slot] = widget;
    g_title_labels[slot] = title_label;
    g_value_labels[slot] = value_label;
    g_value_arcs[slot] = arc;
    g_value_swatches[slot] = swatch;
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

} // namespace

void ui_display_init() {
    if (g_screen) return;

    g_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(g_screen, 0, 0);
    lv_obj_set_style_border_width(g_screen, 0, 0);
    lv_obj_set_scrollable(g_screen, false);

    apply_header_base(g_screen, "Display");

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

lv_obj_t *ui_display_get_screen() {
    return g_screen;
}

void ui_display_on_enter() {
    const AppSettings &settings = storage_manager_get();
    g_state.min_brightness_off = settings.min_brightness_off;
    g_state.manual_brightness_percent = raw_to_percent(settings.manual_brightness);
    g_state.auto_brightness = settings.auto_brightness;
    g_state.boost_brightness_percent = raw_to_percent(settings.boost_brightness);
    g_state.ldr_max_raw = (uint16_t)((settings.ldr_max_raw < 0.0f) ? 0.0f
                                                               : ((settings.ldr_max_raw > 4095.0f) ? 4095.0f
                                                                                                     : settings.ldr_max_raw));
    g_state.boost_duration_ms = settings.boost_duration_ms;
    g_state.auto_led_off_min = settings.auto_led_off_min;
    g_state.tap_boost_enabled = settings.tap_boost_enabled;
    g_state.tap_sensitivity = settings.tap_sensitivity;
    g_state.tap_debounce_ms = settings.tap_debounce_ms;
    g_state.selected_field = UiDisplayField::AUTO_BRIGHTNESS;

    g_base_front_on = led_manager_is_front_on();
    g_base_front_brightness = led_manager_get_front();
    g_base_front_hue = led_manager_get_hue_front();
    g_base_front_sat = led_manager_get_sat_front();
    g_base_back_on = led_manager_is_back_on();
    g_base_back_brightness = led_manager_get_back();
    g_base_back_hue = led_manager_get_hue_back();
    g_base_back_sat = led_manager_get_sat_back();

    stop_realtime_preview();
    update_widgets();
}

void ui_display_refresh_previews() {
    update_widgets();
}

UiDisplayAction ui_display_handle_inputs(int32_t enc1_delta,
                                         int32_t enc2_delta,
                                         bool enc1_pressed,
                                         bool enc2_pressed) {
    if (g_pending_action != UiDisplayAction::NONE) {
        UiDisplayAction out = g_pending_action;
        g_pending_action = UiDisplayAction::NONE;
        return out;
    }

    if (g_pending_action_timer) {
        return UiDisplayAction::NONE;
    }

    if (enc1_pressed) {
        stop_realtime_preview();

        // Undo any LED colour edits made via the Front/Rear LED submenus.
        led_manager_set_hue_sat_front(g_base_front_hue, g_base_front_sat);
        led_manager_set_front(g_base_front_brightness);
        if (led_manager_is_front_on() != g_base_front_on) led_manager_toggle_front();

        led_manager_set_hue_sat_back(g_base_back_hue, g_base_back_sat);
        led_manager_set_back(g_base_back_brightness);
        if (led_manager_is_back_on() != g_base_back_on) led_manager_toggle_back();

        g_state.auto_led_off_min = storage_manager_get().auto_led_off_min;

        trigger_header_flash(false);
        queue_action_after_flash(UiDisplayAction::CANCEL);
        return UiDisplayAction::NONE;
    }

    if (enc1_delta != 0) {
        const int8_t direction = (enc1_delta > 0) ? 1 : -1;
        int32_t steps = (enc1_delta > 0) ? enc1_delta : -enc1_delta;
        while (steps-- > 0) {
            int16_t next = (int16_t)selected_index() + direction;
            if (next < 0) next = FIELD_COUNT - 1;
            if (next >= FIELD_COUNT) next = 0;
            g_state.selected_field = (UiDisplayField)next;
        }
    }

    if (enc2_delta != 0) {
        switch (g_state.selected_field) {
            case UiDisplayField::FRONT_LED:
                update_widgets();
                stop_realtime_preview();
                return UiDisplayAction::ENTER_LED1;
            case UiDisplayField::REAR_LED:
                update_widgets();
                stop_realtime_preview();
                return UiDisplayAction::ENTER_LED2;
            case UiDisplayField::HOME_PAGE:
                update_widgets();
                stop_realtime_preview();
                return UiDisplayAction::ENTER_HOME_PAGE;
            default:
                adjust_selected_field(enc2_delta);
                break;
        }
    }

    update_widgets();

    if (enc2_pressed) {
        stop_realtime_preview();
        trigger_header_flash(true);
        save_state_to_storage();
        queue_action_after_flash(UiDisplayAction::ACCEPT);
        return UiDisplayAction::NONE;
    }

    return UiDisplayAction::NONE;
}
