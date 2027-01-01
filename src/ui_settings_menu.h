#pragma once

#include <lvgl.h>

enum class UiNavState {
    HOME = 0,
    SETTINGS_MAIN,
    SETTINGS_TIME_DATE,
    SETTINGS_ALARM,
    SETTINGS_ALARM_PROFILES,
    SETTINGS_DISPLAY,
    SETTINGS_LED_COLOR,
    SETTINGS_HOME_PAGE,
    SETTINGS_NAP_TIMER,
};

// Build settings screens and bind to the provided Home screen.
void settings_menu_init(lv_obj_t *home_screen);

// Current top-level UI state.
UiNavState settings_menu_get_state();

// True only when Home is active.
bool settings_menu_is_home();

// Router transitions.
void settings_menu_open_main();
void settings_menu_return_home();

// Process input events for non-Home states.
void settings_menu_handle_inputs(int32_t encoder_delta,
                                 bool encoder_pressed,
                                 bool cancel_pressed,
                                 bool accept_pressed);