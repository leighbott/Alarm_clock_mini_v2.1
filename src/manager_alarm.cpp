#include "manager_alarm.h"

#include "manager_audio.h"
#include "manager_led.h"
#include "manager_rtc.h"
#include "manager_storage.h"
#include "ui_alarm_active_window.h"
#include "ui_main_screen.h"
#include "ui_settings_menu.h"

#include <Arduino.h>
#include <math.h>
#include <string.h>

namespace {

static AlarmState g_state = AlarmState::IDLE;

static uint8_t g_base_audio_volume = 0;
static uint8_t g_base_led_front = 0;
static uint8_t g_base_led_back = 0;
static bool g_base_led_front_on = false;
static bool g_base_led_back_on = false;
static uint16_t g_base_led_front_hue = 0;
static uint8_t g_base_led_front_sat = 100;
static uint16_t g_base_led_back_hue = 0;
static uint8_t g_base_led_back_sat = 100;

static uint32_t g_ramp_start_ms = 0;
static uint32_t g_active_start_ms = 0;
static uint32_t g_auto_loud_start_ms = 0;
static bool g_auto_loud_triggered = false;
static uint32_t g_last_match_stamp = 0;
static uint32_t g_skip_stamp = 0;
static bool g_is_test = false;
static bool g_nap_timer_active = false;
static uint32_t g_nap_start_ms = 0;
static uint32_t g_nap_duration_ms = 0;
static uint32_t g_beep_stop_ms = 0;
static constexpr uint32_t REJECT_BEEP_MS = 500U;
static constexpr uint16_t NO_RAMP_OVERRIDE = 0xFFFFU;
static uint32_t g_snooze_until_epoch = 0;
static constexpr uint32_t TAP_SNOOZE_MS = 300U;
static uint32_t g_alarm_target_epoch = 0;
static uint16_t g_flow_vol_ramp_min = 0;
static uint16_t g_flow_sun_ramp_min = 0;
static uint8_t g_flow_end_volume = 0;
static uint8_t g_flow_end_led = 0;
static bool g_flow_immediate_ramp_start = false;
static bool g_audio_started = false;
static bool g_outputs_paused_for_hold = false;
static char g_alarm_path[64] = "/test.mp3";

static bool g_any_btn_prev_held = false;
static uint32_t g_press_start_ms = 0;
static bool g_hold_dismiss_latched = false;

static constexpr uint32_t DISMISS_LED_FADE_MS = 3000U;
static bool g_dismiss_fade_active = false;
static uint32_t g_dismiss_fade_start_ms = 0;
static uint8_t g_dismiss_fade_from = 0;
static uint8_t g_dismiss_fade_to = 0;

static uint8_t clamp_u8(uint8_t v, uint8_t lo, uint8_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint16_t clamp_u16(uint16_t v, uint16_t lo, uint16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static uint8_t ramp_from_one_to_end(uint8_t end_value, uint32_t elapsed_ms, uint32_t total_ms) {
    if (total_ms == 0U) return end_value;
    if (elapsed_ms >= total_ms) return end_value;
    if (end_value <= 1U) return end_value;

    return (uint8_t)(1U + ((uint32_t)(end_value - 1U) * elapsed_ms) / total_ms);
}

static uint8_t led_ramp_from_one_to_end(uint8_t end_value, uint32_t elapsed_ms, uint32_t total_ms) {
    if (total_ms == 0U) return end_value;
    if (elapsed_ms >= total_ms) return end_value;
    static constexpr float MIN_VISIBLE = 20.0f;
    if (end_value <= MIN_VISIBLE) return end_value;

    const float normalized = (float)elapsed_ms / (float)total_ms;
    const float curved = powf(normalized, 2.2f);
    return (uint8_t)lroundf(MIN_VISIBLE + ((float)end_value - MIN_VISIBLE) * curved);
}

static uint32_t epoch_minutes(const DateTime &dt) {
    return dt.unixtime() / 60U;
}

static uint32_t days_from_civil(int32_t year, uint32_t month, uint32_t day) {
    year -= (month <= 2U) ? 1 : 0;
    const int32_t era = (year >= 0 ? year : year - 399) / 400;
    const uint32_t yoe = (uint32_t)(year - era * 400);
    const uint32_t doy = (153U * (month + (month > 2U ? (uint32_t)-3 : 9U)) + 2U) / 5U + day - 1U;
    const uint32_t doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return (uint32_t)(era * 146097 + (int32_t)doe - 719468);
}

static bool is_same_calendar_day(const DateTime &a, const DateTime &b) {
    return a.year() == b.year() && a.month() == b.month() && a.day() == b.day();
}

static DateTime add_days(const DateTime &dt, uint8_t days) {
    const uint32_t shifted = dt.unixtime() + ((uint32_t)days * 24U * 60U * 60U);
    return DateTime(shifted);
}

static void copy_str(char *dst, size_t dst_len, const char *src) {
    if (!dst || dst_len == 0) return;
    dst[0] = '\0';
    if (!src) return;
    strncpy(dst, src, dst_len - 1);
    dst[dst_len - 1] = '\0';
}

static void set_front_output(bool enabled, uint8_t value) {
    if (led_manager_is_front_on() != enabled) {
        led_manager_toggle_front();
    }
    led_manager_set_front(value);
}

static void set_back_output(bool enabled, uint8_t value) {
    if (led_manager_is_back_on() != enabled) {
        led_manager_toggle_back();
    }
    led_manager_set_back(value);
}

static bool any_profile_enabled(const AppSettings &s) {
    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        if (s.alarm_profiles[i].enabled) return true;
    }
    return false;
}

static uint16_t flow_lead_min(const AppSettings &s) {
    return clamp_u16((s.alarm_vol_ramp_min > s.alarm_sun_ramp_min) ? s.alarm_vol_ramp_min : s.alarm_sun_ramp_min, 0, 30);
}

static bool compute_next_scheduled_alarm_epoch(const AppSettings &s,
                                               const DateTime &now,
                                               uint32_t *out_epoch,
                                               uint8_t *out_profile = nullptr,
                                               uint32_t exclude_minute_stamp = 0) {
    if (!out_epoch) {
        return false;
    }

    const uint32_t now_minute = epoch_minutes(now);
    bool found = false;
    uint32_t earliest_epoch = 0;
    uint8_t earliest_profile = 0;

    for (uint8_t profile = 0; profile < ALARM_PROFILE_COUNT; ++profile) {
        const AlarmProfile &alarm = s.alarm_profiles[profile];
        if (!alarm.enabled) continue;

        const DateTime today_alarm(now.year(), now.month(), now.day(), alarm.hour, alarm.minute, 0);
        uint32_t candidate = 0;

        if (s.repeat_mode & 0x80U) {
            candidate = today_alarm.unixtime();
            if ((candidate / 60U) < now_minute) {
                candidate += 24U * 60U * 60U;
            }
        } else {
            for (uint8_t day_offset = 0; day_offset < 7; ++day_offset) {
                const uint8_t candidate_dow = (uint8_t)((now.dayOfTheWeek() + day_offset) % 7U);
                if ((s.repeat_mode & (1U << candidate_dow)) == 0) continue;

                const DateTime candidate_dt = add_days(today_alarm, day_offset);
                const uint32_t day_candidate = candidate_dt.unixtime();
                if ((day_candidate / 60U) < now_minute) continue;
                candidate = day_candidate;
                break;
            }
        }

        if (exclude_minute_stamp != 0 && (candidate / 60U) == exclude_minute_stamp) {
            // Re-evaluate the following occurrence for this profile/day pattern.
            const uint32_t next_day_base = today_alarm.unixtime() + 24U * 60U * 60U;
            if (s.repeat_mode & 0x80U) {
                candidate = (next_day_base / 60U >= now_minute) ? next_day_base : 0;
            } else {
                candidate = 0;
                for (uint8_t day_offset = 1; day_offset <= 7; ++day_offset) {
                    const uint8_t candidate_dow = (uint8_t)((now.dayOfTheWeek() + day_offset) % 7U);
                    if ((s.repeat_mode & (1U << candidate_dow)) == 0) continue;
                    candidate = today_alarm.unixtime() + ((uint32_t)day_offset * 24U * 60U * 60U);
                    break;
                }
            }
        }

        if (candidate != 0 && (!found || candidate < earliest_epoch)) {
            found = true;
            earliest_epoch = candidate;
            earliest_profile = profile;
        }
    }

    if (!found) return false;
    *out_epoch = earliest_epoch;
    if (out_profile) *out_profile = earliest_profile;
    return true;
}

static void restore_pre_alarm_outputs() {
    audio_manager_set_volume(g_base_audio_volume);

    led_manager_set_hue_sat_front(g_base_led_front_hue, g_base_led_front_sat);
    led_manager_set_hue_sat_back(g_base_led_back_hue, g_base_led_back_sat);

    set_front_output(g_base_led_front_on, g_base_led_front);
    set_back_output(g_base_led_back_on, g_base_led_back);
}

static void capture_pre_alarm_outputs() {
    g_base_audio_volume = audio_manager_get_volume();
    g_base_led_front = led_manager_get_front();
    g_base_led_back = led_manager_get_back();
    g_base_led_front_on = led_manager_is_front_on();
    g_base_led_back_on = led_manager_is_back_on();
    g_base_led_front_hue = led_manager_get_hue_front();
    g_base_led_front_sat = led_manager_get_sat_front();
    g_base_led_back_hue = led_manager_get_hue_back();
    g_base_led_back_sat = led_manager_get_sat_back();
}

static void apply_alarm_outputs(bool audio_active,
                                uint8_t volume_pct,
                                bool led_active,
                                uint8_t led_value,
                                bool pause_front_and_audio) {
    if (led_active) {
        set_back_output(true, led_value);
        set_front_output(!pause_front_and_audio, led_value);
    } else if (pause_front_and_audio) {
        set_front_output(false, 0);
    }

    if (audio_active) {
        audio_manager_set_volume(pause_front_and_audio ? 0 : volume_pct);
    }
}

static bool is_sun_ramp_complete(uint32_t now_ms) {
    const uint32_t flow_elapsed_ms = now_ms - g_ramp_start_ms;
    const uint32_t sun_ramp_ms = (uint32_t)g_flow_sun_ramp_min * 60U * 1000U;

    uint32_t sun_start_offset_ms = 0;
    if (!g_flow_immediate_ramp_start) {
        const uint16_t lead_min = (g_flow_vol_ramp_min > g_flow_sun_ramp_min) ? g_flow_vol_ramp_min : g_flow_sun_ramp_min;
        const uint32_t lead_ms = (uint32_t)lead_min * 60U * 1000U;
        sun_start_offset_ms = lead_ms - sun_ramp_ms;
    }

    return (flow_elapsed_ms >= sun_start_offset_ms) &&
           ((sun_ramp_ms == 0U) || ((flow_elapsed_ms - sun_start_offset_ms) >= sun_ramp_ms));
}

static void update_dismiss_led_fade(uint32_t now_ms) {
    if (!g_dismiss_fade_active) return;

    const uint32_t elapsed_ms = now_ms - g_dismiss_fade_start_ms;
    if (elapsed_ms >= DISMISS_LED_FADE_MS) {
        set_back_output(true, g_dismiss_fade_to);
        g_dismiss_fade_active = false;
        return;
    }

    // Sweep the brightness setting linearly; led_manager's gamma curve gives the
    // exact exponential brightness response of the home-screen encoder steps.
    const float t = (float)elapsed_ms / (float)DISMISS_LED_FADE_MS;
    const float value = (float)g_dismiss_fade_from +
                        ((float)g_dismiss_fade_to - (float)g_dismiss_fade_from) * t;
    set_back_output(true, (uint8_t)lroundf(value));
}

static void stop_alarm(bool return_home, bool leave_back_at_end) {
    audio_manager_stop();
    const uint32_t now_ms = millis();
    g_dismiss_fade_active = false;

    if (leave_back_at_end) {
        const uint8_t current_led = led_manager_get_back();
        const bool sun_complete = is_sun_ramp_complete(now_ms);

        set_front_output(false, 0);
        if (!sun_complete && g_flow_end_led > current_led) {
            g_dismiss_fade_from = current_led;
            g_dismiss_fade_to = g_flow_end_led;
            g_dismiss_fade_start_ms = now_ms;
            g_dismiss_fade_active = true;
            set_back_output(true, current_led);
        } else {
            set_back_output(true, g_flow_end_led);
        }
    } else {
        restore_pre_alarm_outputs();
    }

    const AppSettings &s = storage_manager_get();
    g_state = any_profile_enabled(s) ? AlarmState::ARMED : AlarmState::IDLE;
    g_is_test = false;
    g_alarm_target_epoch = 0;
    g_flow_vol_ramp_min = 0;
    g_flow_sun_ramp_min = 0;
    g_flow_end_volume = 0;
    g_flow_end_led = 0;
    g_flow_immediate_ramp_start = false;
    g_audio_started = false;
    g_auto_loud_triggered = false;
    g_auto_loud_start_ms = 0;
    g_outputs_paused_for_hold = false;
    g_any_btn_prev_held = false;
    g_hold_dismiss_latched = false;
    ui_alarm_active_window_set_hold_progress(0.0f);

    if (return_home) {
        settings_menu_return_home();
    }
}

static void start_alarm_flow(uint32_t target_epoch,
                             bool skip_ramp,
                             bool immediate_ramp_start,
                             uint16_t vol_ramp_override_min = NO_RAMP_OVERRIDE,
                             uint16_t sun_ramp_override_min = NO_RAMP_OVERRIDE) {
    const AppSettings &s = storage_manager_get();

    // Whichever alarm flow starts most recently supersedes a pending nap countdown.
    g_nap_timer_active = false;

    const bool replacing_active_flow = (g_state == AlarmState::RAMP_UP || g_state == AlarmState::ACTIVE);
    if (replacing_active_flow) {
        // Keep the original pre-alarm baseline so dismissing still restores user levels.
        audio_manager_stop();
    } else {
        capture_pre_alarm_outputs();
    }

    led_manager_set_hue_sat_front(s.led1_hue, s.led1_sat);
    led_manager_set_hue_sat_back(s.led2_hue, s.led2_sat);

    g_alarm_target_epoch = target_epoch;
    g_ramp_start_ms = millis();
    g_active_start_ms = 0;
    g_auto_loud_start_ms = 0;
    g_auto_loud_triggered = false;
    const uint16_t vol_ramp_min = (vol_ramp_override_min != NO_RAMP_OVERRIDE)
        ? clamp_u16(vol_ramp_override_min, 0, 30)
        : clamp_u16(s.alarm_vol_ramp_min, 0, 30);
    const uint16_t sun_ramp_min = (sun_ramp_override_min != NO_RAMP_OVERRIDE)
        ? clamp_u16(sun_ramp_override_min, 0, 30)
        : clamp_u16(s.alarm_sun_ramp_min, 0, 30);
    g_flow_vol_ramp_min = skip_ramp ? 0 : vol_ramp_min;
    g_flow_sun_ramp_min = skip_ramp ? 0 : sun_ramp_min;
    g_flow_end_volume = clamp_u8(s.alarm_volume, 0, 100);
    g_flow_end_led = clamp_u8(s.alarm_end_brightness, 0, 255);
    g_flow_immediate_ramp_start = immediate_ramp_start && !skip_ramp;
    g_audio_started = false;
    g_outputs_paused_for_hold = false;
    g_hold_dismiss_latched = false;
    g_any_btn_prev_held = false;
    g_press_start_ms = 0;
    g_dismiss_fade_active = false;

    copy_str(g_alarm_path, sizeof(g_alarm_path), (s.alarm_mp3[0] != '\0') ? s.alarm_mp3 : "/test.mp3");

    if (skip_ramp) {
        audio_manager_play_loop(g_alarm_path);
        g_audio_started = true;
        apply_alarm_outputs(true, g_flow_end_volume, true, g_flow_end_led, false);
        g_active_start_ms = g_ramp_start_ms;
        g_state = AlarmState::ACTIVE;
    } else {
        g_state = AlarmState::RAMP_UP;
    }

    // Show snooze info based on settings regardless of test vs. real alarm,
    // so the test alarm display accurately reflects what a real alarm looks like.
    // Note: test alarms still can't actually snooze (see alarm_manager_update).
    ui_alarm_active_window_set_snooze(s.snooze_enabled,
                                      clamp_u16(s.snooze_duration_min, 1, 120));
    ui_alarm_active_window_set_hold_progress(0.0f);
    ui_alarm_active_window_show();
}

static void update_nap_timer(uint32_t now_ms) {
    if (!g_nap_timer_active) return;
    if ((uint32_t)(now_ms - g_nap_start_ms) < g_nap_duration_ms) return;

    g_nap_timer_active = false;
    // Wake ramps begin at the nap end time and reach targets one minute later.
    g_is_test = false;
    start_alarm_flow(rtc_manager_get_time().unixtime(), false, true, 1U, 1U);
}

static bool is_valid_nap_duration_min(uint16_t duration_min) {
    return duration_min == 1U ||
           (duration_min >= 5 && duration_min <= 60 && (duration_min % 5U) == 0U) ||
           (duration_min >= 70 && duration_min <= 180 && (duration_min % 10U) == 0U);
}

static void maybe_complete_once_alarm_for_today(const DateTime &now, uint8_t profile) {
    AppSettings &s = storage_manager_get();
    if (s.repeat_mode & 0x80U) {
        s.alarm_profiles[profile].enabled = false;
        storage_manager_save_alarm();
    }
    g_last_match_stamp = epoch_minutes(now);
}

static bool compute_current_flow_levels(uint32_t now_ms,
                                        bool *out_audio_active,
                                        uint8_t *out_volume,
                                        bool *out_led_active,
                                        uint8_t *out_led_value,
                                        bool *out_is_fully_active) {
    if (!out_audio_active || !out_volume || !out_led_active || !out_led_value || !out_is_fully_active) {
        return false;
    }

    const uint32_t flow_elapsed_ms = now_ms - g_ramp_start_ms;
    const uint32_t vol_ramp_ms = (uint32_t)g_flow_vol_ramp_min * 60U * 1000U;
    const uint32_t sun_ramp_ms = (uint32_t)g_flow_sun_ramp_min * 60U * 1000U;

    uint32_t vol_start_offset_ms = 0;
    uint32_t sun_start_offset_ms = 0;
    if (!g_flow_immediate_ramp_start) {
        const uint16_t lead_min = (g_flow_vol_ramp_min > g_flow_sun_ramp_min) ? g_flow_vol_ramp_min : g_flow_sun_ramp_min;
        const uint32_t lead_ms = (uint32_t)lead_min * 60U * 1000U;
        vol_start_offset_ms = lead_ms - vol_ramp_ms;
        sun_start_offset_ms = lead_ms - sun_ramp_ms;
    }

    *out_audio_active = flow_elapsed_ms >= vol_start_offset_ms;
    *out_led_active = flow_elapsed_ms >= sun_start_offset_ms;
    *out_volume = g_flow_end_volume;
    *out_led_value = g_flow_end_led;

    if (*out_audio_active && vol_ramp_ms > 0U) {
        *out_volume = ramp_from_one_to_end(g_flow_end_volume, flow_elapsed_ms - vol_start_offset_ms, vol_ramp_ms);
    }
    if (*out_led_active && sun_ramp_ms > 0U) {
        *out_led_value = led_ramp_from_one_to_end(g_flow_end_led, flow_elapsed_ms - sun_start_offset_ms, sun_ramp_ms);
    }

    const bool audio_complete = *out_audio_active && ((vol_ramp_ms == 0U) || ((flow_elapsed_ms - vol_start_offset_ms) >= vol_ramp_ms));
    const bool led_complete = *out_led_active && is_sun_ramp_complete(now_ms);
    *out_is_fully_active = audio_complete && led_complete;
    return true;
}

} // namespace

void alarm_manager_init() {
    const AppSettings &s = storage_manager_get();
    g_state = any_profile_enabled(s) ? AlarmState::ARMED : AlarmState::IDLE;

    ui_alarm_active_window_init();
    ui_alarm_active_window_set_hold_progress(0.0f);
}

void alarm_manager_check_trigger() {
    AppSettings &s = storage_manager_get();
    DateTime now = rtc_manager_get_time();

    // Snooze re-trigger is part of an already-started alarm flow and should work
    // even when a one-time alarm has disabled future scheduling.
    if (g_state == AlarmState::SNOOZING) {
        if (now.unixtime() >= g_snooze_until_epoch) {
            start_alarm_flow(g_snooze_until_epoch, true, false);
        }
        return;
    }

    if (!any_profile_enabled(s)) {
        if (g_state == AlarmState::IDLE || g_state == AlarmState::ARMED) {
            g_state = AlarmState::IDLE;
        }
        return;
    }

    if (g_state == AlarmState::IDLE) {
        g_state = AlarmState::ARMED;
    }

    if (g_state != AlarmState::ARMED) {
        return;
    }

    uint32_t alarm_epoch = 0;
    uint8_t profile = 0;
    if (!compute_next_scheduled_alarm_epoch(s, now, &alarm_epoch, &profile)) {
        return;
    }

    const uint32_t alarm_stamp = alarm_epoch / 60U;
    if (g_last_match_stamp == alarm_stamp || g_skip_stamp == alarm_stamp) {
        return;
    }

    const uint16_t lead_min = flow_lead_min(s);
    const uint32_t flow_start_epoch = alarm_epoch - ((uint32_t)lead_min * 60U);

    if (now.unixtime() < flow_start_epoch) {
        return;
    }

    start_alarm_flow(alarm_epoch, false, false);
    maybe_complete_once_alarm_for_today(now, profile);
    g_last_match_stamp = alarm_stamp;
}

void alarm_manager_update(bool enc1_held, bool enc2_held) {
    const AppSettings &s = storage_manager_get();
    const uint32_t now_ms = millis();

    update_nap_timer(now_ms);
    update_dismiss_led_fade(now_ms);

    if (g_beep_stop_ms != 0 && (int32_t)(millis() - g_beep_stop_ms) >= 0) {
        g_beep_stop_ms = 0;
        if (g_state != AlarmState::RAMP_UP && g_state != AlarmState::ACTIVE) {
            audio_manager_stop();
        }
    }

    if (g_state == AlarmState::IDLE || g_state == AlarmState::ARMED || g_state == AlarmState::SNOOZING) {
        return;
    }

    ui_alarm_active_window_update_clock();

    const bool any_held = enc1_held || enc2_held;

    if (any_held && !g_any_btn_prev_held) {
        g_press_start_ms = now_ms;
        g_hold_dismiss_latched = false;
        g_outputs_paused_for_hold = true;
        ui_alarm_active_window_set_hold_progress(0.0f);
    }

    if (g_state == AlarmState::RAMP_UP || g_state == AlarmState::ACTIVE) {
        bool audio_active = false;
        bool led_active = false;
        bool fully_active = false;
        uint8_t vol_now = g_flow_end_volume;
        uint8_t led_now = g_flow_end_led;
        compute_current_flow_levels(now_ms, &audio_active, &vol_now, &led_active, &led_now, &fully_active);

        if (audio_active && !g_audio_started) {
            audio_manager_play_loop(g_alarm_path);
            g_audio_started = true;
        }

        if (fully_active) {
            g_state = AlarmState::ACTIVE;
            if (g_active_start_ms == 0) {
                g_active_start_ms = now_ms;
            }
        } else {
            g_state = AlarmState::RAMP_UP;
        }

        apply_alarm_outputs(audio_active, vol_now, led_active, led_now, g_outputs_paused_for_hold);

        if (g_active_start_ms != 0) {
            if (!g_auto_loud_triggered && s.alarm_auto_loud_min > 0 &&
                (now_ms - g_active_start_ms) >= ((uint32_t)s.alarm_auto_loud_min * 60U * 1000U)) {
                g_auto_loud_triggered = true;
                g_auto_loud_start_ms = now_ms;
            }

            if (g_auto_loud_triggered) {
                set_back_output(true, 255);
                set_front_output(!g_outputs_paused_for_hold, g_outputs_paused_for_hold ? 0 : 255);
                audio_manager_set_volume(g_outputs_paused_for_hold ? 0 : 100);

                if (s.alarm_auto_dismiss_min > 0 &&
                    (now_ms - g_auto_loud_start_ms) >= ((uint32_t)s.alarm_auto_dismiss_min * 60U * 1000U)) {
                    stop_alarm(true, false);
                    return;
                }
            }

            uint32_t active_timeout_ms = 5U * 60U * 1000U;
            if (s.alarm_auto_loud_min > 0) {
                active_timeout_ms = ((uint32_t)s.alarm_auto_loud_min + 5U) * 60U * 1000U;
                if (s.alarm_auto_dismiss_min > 0) {
                    active_timeout_ms = ((uint32_t)s.alarm_auto_loud_min +
                                         (uint32_t)s.alarm_auto_dismiss_min) * 60U * 1000U;
                }
            }
            if ((now_ms - g_active_start_ms) >= active_timeout_ms) {
                stop_alarm(true, false);
                return;
            }
        }
    }

    if (any_held) {
        const uint32_t held_ms = now_ms - g_press_start_ms;
        const uint32_t displayed_held_ms = (held_ms == 0U) ? 1U : held_ms;
        const uint32_t hold_target_ms = (uint32_t)clamp_u8(s.hold_dismiss_sec, 1, 10) * 1000U;

        float progress = (displayed_held_ms >= hold_target_ms)
            ? 1.0f
            : (float)displayed_held_ms / (float)hold_target_ms;
        ui_alarm_active_window_set_hold_progress(progress);

        if (!g_hold_dismiss_latched && held_ms >= hold_target_ms) {
            g_hold_dismiss_latched = true;
            stop_alarm(true, true);
            return;
        }
    }

    if (!any_held && g_any_btn_prev_held) {
        const uint32_t held_ms = now_ms - g_press_start_ms;
        g_outputs_paused_for_hold = false;
        ui_alarm_active_window_set_hold_progress(0.0f);

        // Quick release snoozes; longer-than-tap hold releases just reset the progress ring.
        if (!g_hold_dismiss_latched && !g_is_test && s.snooze_enabled && held_ms < TAP_SNOOZE_MS) {
            audio_manager_stop();
            restore_pre_alarm_outputs();
            g_state = AlarmState::SNOOZING;
            g_snooze_until_epoch = rtc_manager_get_time().unixtime() + ((uint32_t)clamp_u16(s.snooze_duration_min, 1, 120) * 60U);
            settings_menu_return_home();
            g_any_btn_prev_held = false;
            return;
        }
    }

    g_any_btn_prev_held = any_held;
}

void alarm_manager_cancel_dismiss_fade() {
    g_dismiss_fade_active = false;
}

AlarmState alarm_manager_get_state() {
    return g_state;
}

bool alarm_manager_is_alarm_active() {
    return g_state == AlarmState::RAMP_UP || g_state == AlarmState::ACTIVE;
}

bool alarm_manager_is_alarm_screen_visible() {
    if (g_state == AlarmState::RAMP_UP || g_state == AlarmState::ACTIVE) {
        return true;
    }

    lv_obj_t *alarm_screen = ui_alarm_active_window_get_screen();
    return alarm_screen && lv_screen_active() == alarm_screen;
}

bool alarm_manager_get_next_alarm_time(const DateTime &now, DateTime *out_time, bool *out_is_snoozed) {
    if (out_is_snoozed) {
        *out_is_snoozed = false;
    }

    if (g_state == AlarmState::SNOOZING && g_snooze_until_epoch > now.unixtime()) {
        if (out_time) {
            *out_time = DateTime(g_snooze_until_epoch);
        }
        if (out_is_snoozed) {
            *out_is_snoozed = true;
        }
        return true;
    }

    // Skip occurrences that already triggered or were explicitly skipped; otherwise a
    // dismissed ramp-up alarm keeps showing as "next" until its minute has passed.
    uint32_t next_epoch = 0;
    uint32_t exclude_stamp = 0;
    while (true) {
        if (!compute_next_scheduled_alarm_epoch(storage_manager_get(), now, &next_epoch, nullptr, exclude_stamp)) {
            return false;
        }
        const uint32_t candidate_stamp = next_epoch / 60U;
        if (candidate_stamp != g_last_match_stamp && candidate_stamp != g_skip_stamp) {
            break;
        }
        exclude_stamp = candidate_stamp;
    }

    if (out_time) {
        *out_time = DateTime(next_epoch);
    }
    return true;
}

void alarm_manager_validate_and_arm() {
    const AppSettings &s = storage_manager_get();
    g_last_match_stamp = 0;
    if (g_state == AlarmState::RAMP_UP || g_state == AlarmState::ACTIVE || g_state == AlarmState::SNOOZING) {
        return;
    }

    const DateTime now = rtc_manager_get_time();
    uint32_t alarm_epoch = 0;
    if (!compute_next_scheduled_alarm_epoch(s, now, &alarm_epoch)) {
        return;
    }

    const uint32_t flow_start_epoch = alarm_epoch - ((uint32_t)flow_lead_min(s) * 60U);
    if (now.unixtime() < flow_start_epoch) {
        g_skip_stamp = 0;
        return;
    }

    g_skip_stamp = alarm_epoch / 60U;
    audio_manager_play("/beeps/700hz.mp3");
    g_beep_stop_ms = millis() + REJECT_BEEP_MS;
    if (g_beep_stop_ms == 0) {
        g_beep_stop_ms = 1;
    }
}

void alarm_manager_start_test() {
    if (g_state != AlarmState::IDLE && g_state != AlarmState::ARMED) {
        return;
    }
    g_is_test = true;
    start_alarm_flow(rtc_manager_get_time().unixtime(), false, true);
}

bool alarm_manager_start_nap_timer(uint16_t duration_min) {
    if (!is_valid_nap_duration_min(duration_min)) {
        return false;
    }
    g_nap_duration_ms = (uint32_t)duration_min * 60U * 1000U;
    g_nap_start_ms = millis();
    g_nap_timer_active = true;
    return true;
}

void alarm_manager_cancel_nap_timer() {
    g_nap_timer_active = false;
    g_nap_start_ms = 0;
    g_nap_duration_ms = 0;
}

bool alarm_manager_is_nap_timer_active() {
    return g_nap_timer_active;
}

uint32_t alarm_manager_get_nap_timer_remaining_sec() {
    if (!g_nap_timer_active) return 0;
    const uint32_t elapsed_ms = (uint32_t)(millis() - g_nap_start_ms);
    if (elapsed_ms >= g_nap_duration_ms) return 0;
    const uint32_t remaining_ms = g_nap_duration_ms - elapsed_ms;
    return (remaining_ms + 999U) / 1000U;
}
