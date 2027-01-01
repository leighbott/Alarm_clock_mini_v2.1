#pragma once

#include <cstdint>
#include <lvgl.h>

enum class UiAlarmProfilesAction {
    NONE = 0,
    CANCEL,
    ACCEPT,
};

void ui_alarm_profiles_init();
lv_obj_t *ui_alarm_profiles_get_screen();
void ui_alarm_profiles_on_enter();
UiAlarmProfilesAction ui_alarm_profiles_handle_inputs(int32_t encoder_delta,
                                                       bool encoder_pressed,
                                                       bool cancel_pressed,
                                                       bool accept_pressed);