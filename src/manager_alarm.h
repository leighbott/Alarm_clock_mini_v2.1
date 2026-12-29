#pragma once

#include <RTClib.h>
#include <stdint.h>

enum class AlarmState : uint8_t {
    IDLE = 0,
    ARMED,
    RAMP_UP,
    ACTIVE,
    SNOOZING,
};

void alarm_manager_init();

// Call around 1 Hz from loop for RTC trigger checks.
void alarm_manager_check_trigger();

// Call every loop; handles ramping, active-window updates, and input actions.
void alarm_manager_update(bool enc1_held, bool enc2_held);

// Cancels the post-dismiss 3-second LED fade (e.g. on encoder rotation).
void alarm_manager_cancel_dismiss_fade();

// Call after the user changes alarm settings. If the next alarm would start its
// ramp immediately, plays a short rejection beep and skips that occurrence.
void alarm_manager_validate_and_arm();

// Plays the alarm immediately with current settings; does not alter schedules.
void alarm_manager_start_test();

// Starts/replaces a nap countdown. Duration must be 1, 5..60 by 5, or 70..180 by 10 minutes.
// Active nap countdown is runtime-only and is cleared by whichever alarm flow starts next.
bool alarm_manager_start_nap_timer(uint16_t duration_min);
void alarm_manager_cancel_nap_timer();
bool alarm_manager_is_nap_timer_active();
uint32_t alarm_manager_get_nap_timer_remaining_sec();

AlarmState alarm_manager_get_state();
bool alarm_manager_is_alarm_active();
bool alarm_manager_is_alarm_screen_visible();
bool alarm_manager_get_next_alarm_time(const DateTime &now, DateTime *out_time, bool *out_is_snoozed);
