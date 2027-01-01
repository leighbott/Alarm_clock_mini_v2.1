#include "manager_storage.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

static Preferences prefs;
static AppSettings settings;

// NVS namespace — max 15 chars
static constexpr char NS[] = "alarm_clk";

// ── Helpers ───────────────────────────────────────────────────────────────────
static void load_alarm() {
    const bool legacy_alarm_enabled = prefs.getBool("alm_en", false);
    const uint8_t legacy_alarm_hour = prefs.getUChar("alm_hr", 7) % 24;
    const uint8_t legacy_alarm_minute = prefs.getUChar("alm_min", 0) % 60;
    const uint8_t legacy_active_profile = prefs.getUChar("alm_prof", 0);
    bool has_profile_enable_settings = false;

    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        char k[12];
        snprintf(k, sizeof(k), "ap%u_nm", i);
        String nm = prefs.getString(k, settings.alarm_profiles[i].name);
        strncpy(settings.alarm_profiles[i].name, nm.c_str(), ALARM_NAME_MAX);
        settings.alarm_profiles[i].name[ALARM_NAME_MAX] = '\0';
        snprintf(k, sizeof(k), "ap%u_hr", i);
        settings.alarm_profiles[i].hour = prefs.getUChar(k, settings.alarm_profiles[i].hour) % 24;
        snprintf(k, sizeof(k), "ap%u_mn", i);
        settings.alarm_profiles[i].minute = prefs.getUChar(k, settings.alarm_profiles[i].minute) % 60;
        snprintf(k, sizeof(k), "ap%u_en", i);
        has_profile_enable_settings = has_profile_enable_settings || prefs.isKey(k);
        settings.alarm_profiles[i].enabled = prefs.getBool(k, false);
    }

    if (!has_profile_enable_settings && legacy_alarm_enabled) {
        const uint8_t profile = (legacy_active_profile >= 1 && legacy_active_profile <= 3)
            ? (uint8_t)(legacy_active_profile - 1)
            : 0;
        settings.alarm_profiles[profile].hour = legacy_alarm_hour;
        settings.alarm_profiles[profile].minute = legacy_alarm_minute;
        settings.alarm_profiles[profile].enabled = true;
    }
    settings.alarm_volume        = prefs.getUChar  ("alm_vol",      settings.alarm_volume);
    settings.alarm_end_brightness= prefs.getUChar  ("alm_end_brt",  settings.alarm_end_brightness);
    settings.alarm_vol_ramp_min  = prefs.getUShort ("alm_vol_ramp", settings.alarm_vol_ramp_min);
    settings.alarm_sun_ramp_min  = prefs.getUShort ("alm_sun_ramp", settings.alarm_sun_ramp_min);
    settings.alarm_sun_lead_min  = prefs.getUShort ("alm_sun_lead", settings.alarm_sun_lead_min);
    settings.snooze_enabled      = prefs.getBool   ("snz_en",       settings.snooze_enabled);
    settings.snooze_duration_min = prefs.getUShort ("snz_dur",      settings.snooze_duration_min);
    settings.hold_dismiss_sec    = prefs.getUChar  ("hold_sec",     settings.hold_dismiss_sec);
    settings.repeat_mode         = prefs.getUChar  ("alm_rep",      settings.repeat_mode);
    settings.alarm_auto_loud_min = prefs.getUChar  ("alm_loud",     settings.alarm_auto_loud_min);
    settings.alarm_auto_dismiss_min = prefs.getUChar("alm_dism",    settings.alarm_auto_dismiss_min);
    if (settings.alarm_auto_loud_min > 5) settings.alarm_auto_loud_min = 5;
    if (settings.alarm_auto_dismiss_min > 5) settings.alarm_auto_dismiss_min = 5;

    String mp3 = prefs.getString("alm_mp3", settings.alarm_mp3);
    strncpy(settings.alarm_mp3, mp3.c_str(), sizeof(settings.alarm_mp3) - 1);
    settings.alarm_mp3[sizeof(settings.alarm_mp3) - 1] = '\0';
    if (settings.alarm_mp3[0] == '\0') {
        strncpy(settings.alarm_mp3, "/test.mp3", sizeof(settings.alarm_mp3) - 1);
        settings.alarm_mp3[sizeof(settings.alarm_mp3) - 1] = '\0';
    }
}

static void save_alarm() {
    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        char k[12];
        snprintf(k, sizeof(k), "ap%u_nm", i);
        prefs.putString(k, settings.alarm_profiles[i].name);
        snprintf(k, sizeof(k), "ap%u_hr", i);
        prefs.putUChar(k, settings.alarm_profiles[i].hour);
        snprintf(k, sizeof(k), "ap%u_mn", i);
        prefs.putUChar(k, settings.alarm_profiles[i].minute);
        snprintf(k, sizeof(k), "ap%u_en", i);
        prefs.putBool(k, settings.alarm_profiles[i].enabled);
    }
    prefs.putUChar ("alm_vol",      settings.alarm_volume);
    prefs.putUChar ("alm_end_brt",  settings.alarm_end_brightness);
    prefs.putUShort("alm_vol_ramp", settings.alarm_vol_ramp_min);
    prefs.putUShort("alm_sun_ramp", settings.alarm_sun_ramp_min);
    prefs.putUShort("alm_sun_lead", settings.alarm_sun_lead_min);
    prefs.putBool  ("snz_en",       settings.snooze_enabled);
    prefs.putUShort("snz_dur",      settings.snooze_duration_min);
    prefs.putUChar ("hold_sec",     settings.hold_dismiss_sec);
    prefs.putUChar ("alm_rep",      settings.repeat_mode);
    prefs.putUChar ("alm_loud",     settings.alarm_auto_loud_min);
    prefs.putUChar ("alm_dism",     settings.alarm_auto_dismiss_min);
    prefs.putString("alm_mp3",      settings.alarm_mp3);
}

void storage_manager_load_display() {
    settings.min_brightness_off = prefs.getBool ("min_br_off", settings.min_brightness_off);
    settings.manual_brightness  = prefs.getUChar("manual_br",  settings.manual_brightness);
    settings.auto_brightness    = prefs.getBool ("auto_br",    settings.auto_brightness);
    settings.boost_brightness   = prefs.getUChar("boost_br",   settings.boost_brightness);
    settings.ldr_max_raw        = prefs.getFloat("ldr_max_raw", settings.ldr_max_raw);
    settings.boost_duration_ms  = prefs.getUShort("boost_dur", settings.boost_duration_ms);
    if (settings.boost_duration_ms < 500) settings.boost_duration_ms = 500;
    if (settings.boost_duration_ms > 5000) settings.boost_duration_ms = 5000;

    settings.tap_boost_enabled  = prefs.getBool  ("tap_boost_en", settings.tap_boost_enabled);
    settings.tap_sensitivity    = prefs.getUChar ("tap_sens",     settings.tap_sensitivity);
    settings.tap_debounce_ms    = prefs.getUShort("tap_deb_ms",   settings.tap_debounce_ms);
    if (settings.tap_sensitivity < 1) settings.tap_sensitivity = 1;
    if (settings.tap_sensitivity > 20) settings.tap_sensitivity = 20;
    if (settings.tap_debounce_ms < 50) settings.tap_debounce_ms = 50;
    if (settings.tap_debounce_ms > 500) settings.tap_debounce_ms = 500;

    settings.auto_led_off_min   = prefs.getUShort("led_auto_off", settings.auto_led_off_min);
    const uint16_t value = settings.auto_led_off_min;
    if ((value != 1 && value < 10) || value > 360 ||
        (value > 60 && (value % 60) != 0) ||
        (value <= 60 && value != 1 && (value % 10) != 0)) {
        settings.auto_led_off_min = 10;
    }
}

static void save_display() {
    prefs.putBool ("min_br_off", settings.min_brightness_off);
    prefs.putUChar("manual_br",  settings.manual_brightness);
    prefs.putBool ("auto_br",    settings.auto_brightness);
    prefs.putUChar("boost_br",   settings.boost_brightness);
    prefs.putFloat("ldr_max_raw", settings.ldr_max_raw);
    prefs.putUShort("boost_dur", settings.boost_duration_ms);
    prefs.putBool  ("tap_boost_en", settings.tap_boost_enabled);
    prefs.putUChar ("tap_sens",    settings.tap_sensitivity);
    prefs.putUShort("tap_deb_ms",  settings.tap_debounce_ms);
    prefs.putUShort("led_auto_off", settings.auto_led_off_min);
}

static void load_leds() {
    settings.led_front_brightness = prefs.getUChar ("led_fr_br", settings.led_front_brightness);
    settings.led_back_brightness  = prefs.getUChar ("led_bk_br", settings.led_back_brightness);
    settings.led_front_enabled    = prefs.getBool  ("led_fr_en", settings.led_front_enabled);
    settings.led_back_enabled     = prefs.getBool  ("led_bk_en", settings.led_back_enabled);
    settings.led1_hue             = prefs.getUShort("led1_hue",  settings.led1_hue);
    settings.led1_sat             = prefs.getUChar ("led1_sat",  settings.led1_sat);
    settings.led2_hue             = prefs.getUShort("led2_hue",  settings.led2_hue);
    settings.led2_sat             = prefs.getUChar ("led2_sat",  settings.led2_sat);
}

static void save_leds() {
    prefs.putUChar ("led_fr_br", settings.led_front_brightness);
    prefs.putUChar ("led_bk_br", settings.led_back_brightness);
    prefs.putBool  ("led_fr_en", settings.led_front_enabled);
    prefs.putBool  ("led_bk_en", settings.led_back_enabled);
    prefs.putUShort("led1_hue",  settings.led1_hue);
    prefs.putUChar ("led1_sat",  settings.led1_sat);
    prefs.putUShort("led2_hue",  settings.led2_hue);
    prefs.putUChar ("led2_sat",  settings.led2_sat);
}

static void load_other() {
}

static void save_other() {
}

static bool is_valid_nap_duration(uint16_t minutes) {
    return minutes == 1U ||
           (minutes >= 5 && minutes <= 60 && (minutes % 5U) == 0U) ||
           (minutes >= 70 && minutes <= 180 && (minutes % 10U) == 0U);
}

static void load_nap() {
    settings.nap_duration_min = prefs.getUShort("nap_min", settings.nap_duration_min);
    if (!is_valid_nap_duration(settings.nap_duration_min)) {
        settings.nap_duration_min = 20;
    }
}

static void save_nap() {
    if (is_valid_nap_duration(settings.nap_duration_min)) {
        prefs.putUShort("nap_min", settings.nap_duration_min);
    }
}

static void load_home_page() {
    char key[16];
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT; ++i) {
        snprintf(key, sizeof(key), "hm_e%u_fs", (unsigned)i);
        settings.home_elements[i].font_size = prefs.getUChar(key, 0);
        snprintf(key, sizeof(key), "hm_e%u_x", (unsigned)i);
        settings.home_elements[i].x = prefs.getShort(key, -1);
        snprintf(key, sizeof(key), "hm_e%u_y", (unsigned)i);
        settings.home_elements[i].y = prefs.getShort(key, -1);
        snprintf(key, sizeof(key), "hm_e%u_vis", (unsigned)i);
        settings.home_elements[i].visible = prefs.getUChar(key, 1);
        snprintf(key, sizeof(key), "hm_e%u_col", (unsigned)i);
        settings.home_elements[i].color_rgb565 = prefs.getUShort(key, 0xFFFF);
        snprintf(key, sizeof(key), "hm_e%u_cc", (unsigned)i);
        // Legacy entries without the flag only treated non-white colours as customized.
        settings.home_elements[i].color_customized = prefs.getUChar(
            key, settings.home_elements[i].color_rgb565 != 0xFFFF ? 1 : 0);
    }
    settings.home_background_color_rgb565 = prefs.getUShort("hm_bg_col", 0x0000);
}

void storage_manager_save_home_element(uint8_t index) {
    if (index >= UI_HOME_ELEMENT_COUNT) return;
    char key[16];
    const UiElementConfig &e = settings.home_elements[index];
    snprintf(key, sizeof(key), "hm_e%u_fs", (unsigned)index);
    prefs.putUChar(key, e.font_size);
    snprintf(key, sizeof(key), "hm_e%u_x", (unsigned)index);
    prefs.putShort(key, e.x);
    snprintf(key, sizeof(key), "hm_e%u_y", (unsigned)index);
    prefs.putShort(key, e.y);
    snprintf(key, sizeof(key), "hm_e%u_vis", (unsigned)index);
    prefs.putUChar(key, e.visible);
    snprintf(key, sizeof(key), "hm_e%u_col", (unsigned)index);
    prefs.putUShort(key, e.color_rgb565);
    snprintf(key, sizeof(key), "hm_e%u_cc", (unsigned)index);
    prefs.putUChar(key, e.color_customized ? 1 : 0);
}

void storage_manager_save_home_background() {
    prefs.putUShort("hm_bg_col", settings.home_background_color_rgb565);
}

// ── Public API ────────────────────────────────────────────────────────────────
void storage_manager_init() {
    // Apply defaults by direct field assignment (avoids C++ constexpr char[] issues)
    for (uint8_t i = 0; i < ALARM_PROFILE_COUNT; ++i) {
        snprintf(settings.alarm_profiles[i].name, sizeof(settings.alarm_profiles[i].name), "Alarm %u", i + 1);
        settings.alarm_profiles[i].hour = 7;
        settings.alarm_profiles[i].minute = 0;
        settings.alarm_profiles[i].enabled = false;
    }
    strncpy(settings.alarm_mp3, "/test.mp3", sizeof(settings.alarm_mp3) - 1);
    settings.alarm_mp3[sizeof(settings.alarm_mp3) - 1] = '\0';
    settings.alarm_volume         = 80;
    settings.alarm_end_brightness = 200;
    settings.alarm_vol_ramp_min   = 5;
    settings.alarm_sun_ramp_min   = 20;
    settings.alarm_sun_lead_min   = 20;
    settings.snooze_enabled       = true;
    settings.snooze_duration_min  = 9;
    settings.hold_dismiss_sec     = 3;
    settings.repeat_mode          = 0x80;   // once
    settings.alarm_auto_loud_min  = 0;
    settings.alarm_auto_dismiss_min = 0;
    settings.min_brightness_off   = false;
    settings.manual_brightness    = 128;
    settings.auto_brightness      = true;
    settings.boost_brightness     = 200;
    settings.ldr_max_raw          = 2500.0f;
    settings.boost_duration_ms    = 2000;
    settings.tap_boost_enabled    = true;
    settings.tap_sensitivity      = 15;
    settings.tap_debounce_ms      = 200;
    settings.led_front_brightness = 128;
    settings.led_back_brightness  = 128;
    settings.led_front_enabled    = false;
    settings.led_back_enabled     = false;
    settings.led1_hue             = 0;
    settings.led1_sat             = 100;
    settings.led2_hue             = 0;
    settings.led2_sat             = 100;
    settings.auto_led_off_min     = 10;
    settings.nap_duration_min     = 20;
    for (uint8_t i = 0; i < UI_HOME_ELEMENT_COUNT; ++i) {
        settings.home_elements[i].font_size = 0;
        settings.home_elements[i].x = -1;
        settings.home_elements[i].y = -1;
        settings.home_elements[i].visible = 1;
        settings.home_elements[i].color_rgb565 = 0xFFFF;
        settings.home_elements[i].color_customized = 0;
    }
    settings.home_background_color_rgb565 = 0x0000;

    prefs.begin(NS, false);              // read-write mode

    load_alarm();
    storage_manager_load_display();
    load_leds();
    load_other();
    load_nap();
    load_home_page();

    Serial.println("Storage: settings loaded from NVS");
}

AppSettings& storage_manager_get() {
    return settings;
}

void storage_manager_save_all() {
    save_alarm();
    save_display();
    save_leds();
    save_other();
    save_nap();
}

void storage_manager_save_alarm() {
    save_alarm();
}

void storage_manager_save_display() {
    save_display();
}

void storage_manager_save_leds() {
    save_leds();
}

void storage_manager_save_other() {
    save_other();
}

void storage_manager_save_nap() {
    save_nap();
}
