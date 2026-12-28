#pragma once

#include <cstdint>
#include <lvgl.h>

enum class UiNapTimerAction {
    NONE = 0,
    CANCEL,
    ACCEPT,
};

void ui_nap_timer_init();
lv_obj_t *ui_nap_timer_get_screen();
void ui_nap_timer_on_enter();
uint16_t ui_nap_timer_get_duration_min();
UiNapTimerAction ui_nap_timer_handle_inputs(int32_t enc1_delta,
                                            int32_t enc2_delta,
                                            bool enc1_pressed,
                                            bool enc2_pressed);