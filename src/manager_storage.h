#pragma once

#include <stdint.h>
#include <stdbool.h>

// ── Home screen element customization ─────────────────────────────────────────
static constexpr uint8_t UI_HOME_ELEMENT_COUNT = 11;

struct UiElementConfig {
    uint8_t  font_size;    // pt size (16/24/32/48/64/80); 0 = not customized, use built-in default
    int16_t  x;
    int16_t  y;
    uint8_t  visible;      // 0 = hidden, 1 = shown (always concrete, default 1)
    uint16_t color_rgb565; // packed RGB565 custom colour (used when color_customized != 0)
    uint8_t  color_customized; // 1 = use color_rgb565 literally (including 0xFFFF white), 0 = built-in default
};

static constexpr uint8_t ALARM_PROFILE_COUNT = 5;
static constexpr uint8_t ALARM_NAME_MAX = 10;

struct AlarmProfile {
    char    name[ALARM_NAME_MAX + 1];
    uint8_t hour;
    uint8_t minute;
    bool    enabled;
};

// ── All persistent settings ───────────────────────────────────────────────────
struct AppSettings {
    // Alarm
    AlarmProfile alarm_profiles[ALARM_PROFILE_COUNT];
    char     alarm_mp3[64];          // path on SD, e.g. "/alarm.mp3"
    uint8_t  alarm_volume;           // 0–100 %
    uint8_t  alarm_end_brightness;   // LED brightness at end of sunrise, 0–255
    uint16_t alarm_vol_ramp_min;     // volume ramp duration, minutes
    uint16_t alarm_sun_ramp_min;     // sunrise ramp duration, minutes
    uint16_t alarm_sun_lead_min;     // sunrise lead-in before alarm, minutes
    bool     snooze_enabled;
    uint16_t snooze_duration_min;    // snooze duration, minutes
    uint8_t  hold_dismiss_sec;       // hold-to-dismiss duration, seconds
    uint8_t  repeat_mode;            // bit7=once, bit0..6=Sun..Sat
    uint8_t  alarm_auto_loud_min;    // 0=off, otherwise minutes after alarm becomes active
    uint8_t  alarm_auto_dismiss_min; // 0=off, minutes after Auto Loud

    // Display
    bool     min_brightness_off;     // true = screen off at minimum, false = value 1
    uint8_t  manual_brightness;      // 0–255
    bool     auto_brightness;
    uint8_t  boost_brightness;       // 0–255
    float    ldr_max_raw;            // ADC scale ceiling for auto brightness mapping
    uint16_t boost_duration_ms;      // display boost hold duration, 500–5000 ms
    bool     tap_boost_enabled;      // MPU6050 tap-to-boost enable
    uint8_t  tap_sensitivity;        // 1–20, higher = more sensitive (smaller MOT_THR)
    uint16_t tap_debounce_ms;        // minimum interval between tap triggers (50–500 ms)

    // LEDs (last known state — restored on boot)
    uint8_t  led_front_brightness;   // 0–255
    uint8_t  led_back_brightness;    // 0–255
    bool     led_front_enabled;
    bool     led_back_enabled;
    uint16_t led1_hue;               // 0–360 degrees
    uint8_t  led1_sat;               // 0–100 %
    uint16_t led2_hue;               // 0–360 degrees
    uint8_t  led2_sat;               // 0–100 %
    uint16_t auto_led_off_min;       // inactivity timeout in minutes, 10–360

    // Nap timer (last started duration; active countdown is runtime-only)
    uint16_t nap_duration_min;

    // Home page customization
    UiElementConfig home_elements[UI_HOME_ELEMENT_COUNT];
    uint16_t        home_background_color_rgb565;
};

// ── API ───────────────────────────────────────────────────────────────────────
void              storage_manager_init();   // load from NVS (call before UI init)

AppSettings&      storage_manager_get();   // direct mutable reference

void              storage_manager_save_all();          // write everything to NVS
void              storage_manager_save_alarm();        // alarm fields only
void              storage_manager_load_display();      // display fields only
void              storage_manager_save_display();      // display fields only
void              storage_manager_save_leds();         // LED fields only
void              storage_manager_save_other();        // Other-menu fields
void              storage_manager_save_nap();          // last started nap duration
void              storage_manager_save_home_element(uint8_t index); // one home-page element
void              storage_manager_save_home_background();
