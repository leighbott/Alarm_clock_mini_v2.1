#pragma once

#include <lvgl.h>
#include <stdint.h>

void ui_alarm_active_window_init();
void ui_alarm_active_window_show();
void ui_alarm_active_window_hide();

// Right-hand snooze info: "Tap to snooze / N min", or "No snooze" when disabled.
void ui_alarm_active_window_set_snooze(bool snooze_enabled, uint16_t snooze_min);
void ui_alarm_active_window_set_hold_progress(float progress_0_to_1);
void ui_alarm_active_window_update_clock();

lv_obj_t *ui_alarm_active_window_get_screen();
