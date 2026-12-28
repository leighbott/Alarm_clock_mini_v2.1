#include "ui_settings_menu.h"
#include "ui_alarm_menu.h"
#include "ui_alarm_profiles_menu.h"
#include "ui_display_menu.h"
#include "ui_led_color_menu.h"
#include "ui_home_page_menu.h"
#include "ui_time_date.h"
#include "ui_nap_timer_menu.h"
#include "ui_main_screen.h"
#include "manager_storage.h"
#include "manager_alarm.h"
#include "manager_led.h"

#include <lvgl.h>
#include <string.h>

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
// Headerless full-screen looping wheel showing exactly 3 rows (above, centre, below).
// Montserrat 24 (27 px line height) for neighbours, Montserrat 32 (35 px, next enabled
// size since 28 is disabled) for the selected row. With 18 px line spacing (45 px pitch)
// on the 142 px screen (mid_y1 = 58): line boxes sit at y = 13..39 (above), 58..84
// (centre grid) and 103..129 (below), with selected text drawn at 54..88 centred at 71.
// The next rows out end at -32 and start at 148, completely off-screen.
static constexpr int ROLLER_LINE_SPACE = 18;
static constexpr uint32_t ROLLER_ANIM_MS = 80;      // short glide for single detents
static constexpr uint32_t ROLLER_RAPID_MS = 80;     // faster cadence snaps 1:1 (no lag)
static constexpr uint8_t ROW_COUNT = 5;
static constexpr uint8_t NAP_TIMER_ROW_INDEX = 2;

static UiNavState g_state = UiNavState::HOME;
static lv_obj_t *g_home_screen = nullptr;
static lv_obj_t *g_main_screen = nullptr;
static lv_obj_t *g_roller = nullptr;
static uint8_t g_selected_row = 0;
static uint32_t g_last_row_move_ms = 0;
static lv_obj_t *g_led_color_screen = nullptr;
static lv_obj_t *g_alarm_profiles_screen = nullptr;

static const char *g_row_titles[ROW_COUNT] = {
    LV_SYMBOL_BELL " Alarm Profiles",
    LV_SYMBOL_SETTINGS " Alarm Settings",
    LV_SYMBOL_REFRESH " Nap Timer",
    LV_SYMBOL_EDIT " Time & Date",
    LV_SYMBOL_IMAGE " Display",
};

static void route_to_home();
static void route_to_main_settings();
static void route_to_display();
static void route_to_led_color(LedStrip strip);
static void route_to_home_page();
static void route_to_alarm_profiles();

static void update_row_focus() {
    if (!g_roller) return;
    lv_roller_set_selected(g_roller, g_selected_row, LV_ANIM_OFF);
}

static void build_main_settings_screen() {
    g_main_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_main_screen, DISP_W, DISP_H);
    lv_obj_set_style_bg_color(g_main_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(g_main_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(g_main_screen, 0, 0);
    lv_obj_set_style_border_width(g_main_screen, 0, 0);
    lv_obj_set_scrollable(g_main_screen, false);

    char options[160] = "";
    for (uint8_t i = 0; i < ROW_COUNT; ++i) {
        if (i > 0) strcat(options, "\n");
        strncat(options, g_row_titles[i], sizeof(options) - strlen(options) - 1);
    }

    g_roller = lv_roller_create(g_main_screen);
    lv_obj_set_size(g_roller, DISP_W, DISP_H);
    lv_obj_set_pos(g_roller, 0, 0);
    lv_obj_set_scrollbar_mode(g_roller, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_clickable(g_roller, false);
    lv_roller_set_options(g_roller, options, LV_ROLLER_MODE_INFINITE);

    lv_obj_set_style_bg_color(g_roller, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g_roller, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(g_roller, 0, LV_PART_MAIN);
    lv_obj_set_style_outline_width(g_roller, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(g_roller, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(g_roller, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(g_roller, &lv_font_montserrat_24, LV_PART_MAIN);
    lv_obj_set_style_text_color(g_roller, lv_color_make(0xC8, 0xC8, 0xC8), LV_PART_MAIN);
    lv_obj_set_style_text_line_space(g_roller, ROLLER_LINE_SPACE, LV_PART_MAIN);
    lv_obj_set_style_text_align(g_roller, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_anim_duration(g_roller, ROLLER_ANIM_MS, LV_PART_MAIN);

    lv_obj_set_style_bg_color(g_roller, lv_color_make(0x22, 0x22, 0x22), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(g_roller, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_radius(g_roller, 6, LV_PART_SELECTED);
    lv_obj_set_style_border_width(g_roller, 2, LV_PART_SELECTED);
    lv_obj_set_style_border_color(g_roller, lv_color_white(), LV_PART_SELECTED);
    lv_obj_set_style_border_opa(g_roller, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_outline_width(g_roller, 0, LV_PART_SELECTED);
    lv_obj_set_style_text_font(g_roller, &lv_font_montserrat_32, LV_PART_SELECTED);
    lv_obj_set_style_text_color(g_roller, lv_color_white(), LV_PART_SELECTED);
    lv_obj_set_style_text_align(g_roller, LV_TEXT_ALIGN_CENTER, LV_PART_SELECTED);

    g_selected_row = 0;
    update_row_focus();
}

static void route_to_home() {
    if (!g_home_screen) return;
    g_state = UiNavState::HOME;
    lv_screen_load(g_home_screen);
}

static void route_to_main_settings() {
    if (!g_main_screen) return;
    g_state = UiNavState::SETTINGS_MAIN;
    g_selected_row = 0;
    update_row_focus();
    lv_screen_load(g_main_screen);
}

static void route_to_alarm_profiles() {
    if (!g_alarm_profiles_screen) return;
    ui_alarm_profiles_on_enter();
    g_state = UiNavState::SETTINGS_ALARM_PROFILES;
    lv_screen_load(g_alarm_profiles_screen);
}

static void route_to_display() {
    if (!ui_display_get_screen()) return;
    g_state = UiNavState::SETTINGS_DISPLAY;
    ui_display_refresh_previews();
    lv_screen_load(ui_display_get_screen());
}

static void route_to_led_color(LedStrip strip) {
    if (!g_led_color_screen) return;
    ui_led_color_menu_on_enter(strip);
    g_state = UiNavState::SETTINGS_LED_COLOR;
    lv_screen_load(g_led_color_screen);
}

static void route_to_home_page() {
    ui_home_page_menu_on_enter();
    g_state = UiNavState::SETTINGS_HOME_PAGE;
    lv_screen_load(ui_home_page_menu_get_screen());
}

static void route_to_child(uint8_t idx) {
    switch (idx) {
        case 0: // Alarm Profiles
            route_to_alarm_profiles();
            break;
        case 1: // Alarm Settings
            if (ui_alarm_get_screen()) {
                ui_alarm_on_enter();
                g_state = UiNavState::SETTINGS_ALARM;
                lv_screen_load(ui_alarm_get_screen());
            }
            break;
        case 2: // Nap Timer
            if (!ui_nap_timer_get_screen()) {
                ui_nap_timer_init();
            }
            if (ui_nap_timer_get_screen()) {
                ui_nap_timer_on_enter();
                g_state = UiNavState::SETTINGS_NAP_TIMER;
                lv_screen_load(ui_nap_timer_get_screen());
            }
            break;
        case 3: // Time & Date
            if (ui_time_date_get_screen()) {
                ui_time_date_on_enter();
                g_state = UiNavState::SETTINGS_TIME_DATE;
                lv_screen_load(ui_time_date_get_screen());
            }
            break;
        case 4: // Display
            if (!ui_display_get_screen()) {
                ui_display_init();
            }
            if (ui_display_get_screen()) {
                ui_display_on_enter();
                g_state = UiNavState::SETTINGS_DISPLAY;
                lv_screen_load(ui_display_get_screen());
            }
            break;
    }
}

} // namespace

void settings_menu_init(lv_obj_t *home_screen) {
    g_home_screen = home_screen;
    g_state = UiNavState::HOME;

    build_main_settings_screen();
    ui_time_date_init();
    ui_nap_timer_init();
    ui_alarm_init();
    ui_alarm_profiles_init();
    g_alarm_profiles_screen = ui_alarm_profiles_get_screen();
    ui_led_color_menu_init();
    g_led_color_screen = ui_led_color_menu_get_screen();
    ui_home_page_menu_init();
    ui_display_init();
}

UiNavState settings_menu_get_state() {
    return g_state;
}

bool settings_menu_is_home() {
    return g_state == UiNavState::HOME;
}

void settings_menu_open_main() {
    route_to_main_settings();
}

void settings_menu_return_home() {
    // Abort any uncommitted Home Page draft/flash preview before showing Home.
    ui_home_page_menu_abort_session();
    ui_main_screen_set_nap_preview(false);
    route_to_home();
}

void settings_menu_handle_inputs(int32_t enc1_delta,
                                 int32_t enc2_delta,
                                 bool enc1_pressed,
                                 bool enc2_pressed) {
    switch (g_state) {
        case UiNavState::SETTINGS_MAIN: {
            if (enc1_pressed) {
                route_to_home();
                return;
            }

            if (enc2_pressed) {
                route_to_home();
                return;
            }

            if (enc1_delta != 0) {
                const int8_t direction = (enc1_delta > 0) ? 1 : -1;
                int32_t steps = (enc1_delta > 0) ? enc1_delta : -enc1_delta;
                while (steps-- > 0) {
                    int16_t next = (int16_t)g_selected_row + direction;
                    if (next < 0) next = (int16_t)ROW_COUNT - 1;
                    if (next >= (int16_t)ROW_COUNT) next = 0;
                    g_selected_row = (uint8_t)next;
                }
                // Single, spaced-out detents get a brief smooth glide. Multi-step or
                // rapid consecutive detents snap directly (LV_ANIM_OFF) so the list
                // tracks the encoder 1:1 instead of restarting an ease-out chase and
                // tripping LVGL's shortest-wrap direction guess on large jumps.
                if (g_roller) {
                    const uint32_t now_ms = millis();
                    const bool rapid = (enc1_delta > 1 || enc1_delta < -1) ||
                                       (now_ms - g_last_row_move_ms < ROLLER_RAPID_MS);
                    g_last_row_move_ms = now_ms;
                    lv_roller_set_selected(g_roller, g_selected_row,
                                           rapid ? LV_ANIM_OFF : LV_ANIM_ON);
                }
            }

            if (enc2_delta != 0) {
                route_to_child(g_selected_row);
            }
            return;
        }

        case UiNavState::SETTINGS_NAP_TIMER: {
            const UiNapTimerAction action = ui_nap_timer_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiNapTimerAction::CANCEL) {
                if (alarm_manager_is_nap_timer_active()) {
                    alarm_manager_cancel_nap_timer();
                    ui_main_screen_set_nap_preview(false);
                    ui_main_screen_refresh_nap();
                    route_to_home();
                } else {
                    route_to_main_settings();
                    // Keep focus on Nap Timer when returning to the list.
                    g_selected_row = NAP_TIMER_ROW_INDEX;
                    update_row_focus();
                }
            } else if (action == UiNapTimerAction::ACCEPT) {
                const uint16_t duration_min = ui_nap_timer_get_duration_min();
                AppSettings &settings = storage_manager_get();
                if (settings.nap_duration_min != duration_min) {
                    settings.nap_duration_min = duration_min;
                    storage_manager_save_nap();
                }
                if (alarm_manager_start_nap_timer(duration_min)) {
                    route_to_home();
                    ui_main_screen_refresh_nap();
                }
            }
            return;
        }

        case UiNavState::SETTINGS_TIME_DATE: {
            const UiTimeDateAction action = ui_time_date_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiTimeDateAction::CANCEL) {
                route_to_main_settings();
            } else if (action == UiTimeDateAction::ACCEPT) {
                route_to_main_settings();
            }
            return;
        }

        case UiNavState::SETTINGS_DISPLAY: {
            const UiDisplayAction action = ui_display_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiDisplayAction::CANCEL) {
                route_to_main_settings();
            } else if (action == UiDisplayAction::ACCEPT) {
                route_to_main_settings();
            } else if (action == UiDisplayAction::ENTER_LED1) {
                route_to_led_color(LED_STRIP_FRONT);
            } else if (action == UiDisplayAction::ENTER_LED2) {
                route_to_led_color(LED_STRIP_BACK);
            } else if (action == UiDisplayAction::ENTER_HOME_PAGE) {
                route_to_home_page();
            }
            return;
        }

        case UiNavState::SETTINGS_ALARM: {
            const UiAlarmAction action = ui_alarm_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiAlarmAction::CANCEL) {
                route_to_main_settings();
            } else if (action == UiAlarmAction::ACCEPT) {
                route_to_main_settings();
            } else if (action == UiAlarmAction::TEST_ALARM) {
                alarm_manager_start_test();
            }
            return;
        }

        case UiNavState::SETTINGS_ALARM_PROFILES: {
            const UiAlarmProfilesAction action = ui_alarm_profiles_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiAlarmProfilesAction::CANCEL || action == UiAlarmProfilesAction::ACCEPT) {
                route_to_main_settings();
            }
            return;
        }

        case UiNavState::SETTINGS_LED_COLOR: {
            const UiLedColorAction action = ui_led_color_menu_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiLedColorAction::CANCEL || action == UiLedColorAction::ACCEPT) {
                route_to_display();
            }
            return;
        }

        case UiNavState::SETTINGS_HOME_PAGE: {
            const UiHomePageAction action = ui_home_page_menu_handle_inputs(
                enc1_delta,
                enc2_delta,
                enc1_pressed,
                enc2_pressed);
            if (action == UiHomePageAction::CANCEL || action == UiHomePageAction::ACCEPT) {
                route_to_display();
            }
            return;
        }

        case UiNavState::HOME:
        default:
            return;
    }
}