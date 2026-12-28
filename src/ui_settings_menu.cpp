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

namespace {

static constexpr int DISP_W = 428;
static constexpr int DISP_H = 142;
static constexpr int HEADER_H = 34;
static constexpr int CONTENT_Y = 36;
static constexpr int CONTENT_H = DISP_H - CONTENT_Y;
static constexpr int ROW_H = 24;
static constexpr uint8_t ROW_COUNT = 5;
static constexpr uint8_t NAP_TIMER_ROW_INDEX = 2;

static UiNavState g_state = UiNavState::HOME;
static lv_obj_t *g_home_screen = nullptr;
static lv_obj_t *g_main_screen = nullptr;
static lv_obj_t *g_header_cancel_bg = nullptr;
static lv_obj_t *g_header_accept_bg = nullptr;
static lv_timer_t *g_header_flash_timer = nullptr;
static lv_timer_t *g_home_route_timer = nullptr;
static bool g_route_home_after_flash = false;
static lv_obj_t *g_rows[ROW_COUNT] = {nullptr};
static lv_obj_t *g_row_labels[ROW_COUNT] = {nullptr};
static uint8_t g_selected_row = 0;
static lv_obj_t *g_led_color_screen = nullptr;
static lv_obj_t *g_alarm_profiles_screen = nullptr;

static const char *g_row_titles[ROW_COUNT] = {
    "Alarm Profiles",
    "Alarm Settings",
    "Nap Timer",
    "Time & Date",
    "Display",
};

static void route_to_home();
static void route_to_main_settings();
static void route_to_display();
static void route_to_led_color(LedStrip strip);
static void route_to_home_page();
static void route_to_alarm_profiles();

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

static void home_route_timer_cb(lv_timer_t *timer) {
    (void)timer;
    g_home_route_timer = nullptr;
    if (g_route_home_after_flash) {
        g_route_home_after_flash = false;
        route_to_home();
    }
}

static void queue_route_home_after_flash() {
    g_route_home_after_flash = true;
    if (g_home_route_timer) lv_timer_del(g_home_route_timer);
    g_home_route_timer = lv_timer_create(home_route_timer_cb, 120, nullptr);
    lv_timer_set_repeat_count(g_home_route_timer, 1);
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
    lv_label_set_text(lbl_cancel, "Home");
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
    lv_label_set_text(lbl_accept, "Home");
    lv_obj_set_style_text_font(lbl_accept, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_accept, lv_color_white(), 0);
    lv_obj_center(lbl_accept);
    lv_obj_set_clickable(lbl_accept, false);
    lv_obj_set_click_focusable(lbl_accept, false);

    if (screen == g_main_screen) {
        g_header_cancel_bg = cancel_bg;
        g_header_accept_bg = accept_bg;
    }
}

static void update_row_focus() {
    for (uint8_t i = 0; i < ROW_COUNT; ++i) {
        if (!g_rows[i]) continue;
        if (i == g_selected_row) {
            lv_obj_add_state(g_rows[i], LV_STATE_FOCUSED);
            lv_obj_scroll_to_view(g_rows[i], LV_ANIM_OFF);
        } else {
            lv_obj_clear_state(g_rows[i], LV_STATE_FOCUSED);
        }
    }
}

static void build_main_settings_screen() {
    g_main_screen = lv_obj_create(nullptr);
    lv_obj_set_size(g_main_screen, DISP_W, DISP_H);
    lv_obj_set_style_pad_all(g_main_screen, 0, 0);
    lv_obj_set_style_border_width(g_main_screen, 0, 0);
    lv_obj_set_scrollable(g_main_screen, false);

    apply_header_base(g_main_screen, "Settings");

    lv_obj_t *content = lv_obj_create(g_main_screen);
    lv_obj_set_size(content, DISP_W, CONTENT_H);
    lv_obj_set_pos(content, 0, CONTENT_Y);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 2, 0);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);

    for (uint8_t i = 0; i < ROW_COUNT; ++i) {
        lv_obj_t *row = lv_obj_create(content);
        lv_obj_set_size(row, DISP_W - 8, ROW_H - 2);
        lv_obj_set_pos(row, 0, i * ROW_H);
        lv_obj_set_style_bg_color(row, lv_color_make(0x22, 0x22, 0x22), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(row, 3, LV_PART_MAIN);
        lv_obj_set_style_border_width(row, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
        lv_obj_set_scrollable(row, false);

        lv_obj_set_style_border_width(row, 2, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_set_style_border_color(row, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);

        lv_obj_t *label = lv_label_create(row);
        lv_label_set_text(label, g_row_titles[i]);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_set_clickable(label, false);
        lv_obj_set_click_focusable(label, false);

        g_rows[i] = row;
        g_row_labels[i] = label;
    }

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
            if (g_route_home_after_flash || g_home_route_timer) {
                return;
            }

            if (enc1_pressed) {
                trigger_header_flash(false);
                queue_route_home_after_flash();
                return;
            }

            if (enc2_pressed) {
                trigger_header_flash(true);
                queue_route_home_after_flash();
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
                update_row_focus();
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