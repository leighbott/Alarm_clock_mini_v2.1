#include <Arduino.h>
#include <SPI.h>
#include <lvgl.h>
#include "pins_config.h"
#include "manager_input.h"
#include "manager_rtc.h"
#include "manager_sensor.h"
#include "manager_storage.h"
#include "manager_led.h"
#include "manager_audio.h"
#include "manager_brightness.h"
#include "manager_tap.h"
#include "manager_alarm.h"
#include "ui_main_screen.h"
#include "ui_settings_menu.h"

#define SPI_CLK_HZ  40000000UL
#define TFT_BL_LEDC_CH 0

// NV3007 bring-up toggles for quick field testing
#define NV3007_GAP_X        0
#define NV3007_GAP_Y        12
#define NV3007_USE_INVERT   0
#define NV3007_COLOR_SWAPPED 1

// ── Backlight (LEDC) ──────────────────────────────────────────────────────────
static void display_backlight_init(void) {
    ledcSetup(TFT_BL_LEDC_CH, 44100, 8);  // channel 0, frequency 44100 Hz, 8-bit resolution
    ledcAttachPin(PIN_TFT_BLK, TFT_BL_LEDC_CH);  // attach pin to configured channel
}

void display_set_brightness(uint8_t brightness) {
    // ledcWrite first argument is channel, not GPIO number.
    ledcWrite(TFT_BL_LEDC_CH, brightness);
}

// ── NV3007 SPI callbacks ──────────────────────────────────────────────────────
// SPI bus already initialised by audio_manager_init() — reuse it here.

static void nv3007_send_cmd(lv_display_t *disp, const uint8_t *cmd, size_t cmd_size,
                             const uint8_t *param, size_t param_size)
{
    SPI.beginTransaction(SPISettings(SPI_CLK_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_TFT_DC, LOW);
    digitalWrite(PIN_TFT_CS, LOW);
    SPI.transferBytes(cmd, nullptr, cmd_size);
    if (param && param_size > 0) {
        digitalWrite(PIN_TFT_DC, HIGH);
        SPI.transferBytes(param, nullptr, param_size);
    }
    digitalWrite(PIN_TFT_CS, HIGH);
    SPI.endTransaction();
}

static void nv3007_send_color(lv_display_t *disp, const uint8_t *cmd, size_t cmd_size,
                               uint8_t *param, size_t param_size)
{
    SPI.beginTransaction(SPISettings(SPI_CLK_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_TFT_CS, LOW);
    digitalWrite(PIN_TFT_DC, LOW);
    SPI.transferBytes(cmd, nullptr, cmd_size);
    if (param && param_size > 0) {
        digitalWrite(PIN_TFT_DC, HIGH);
        SPI.transferBytes(param, nullptr, param_size);
    }
    digitalWrite(PIN_TFT_CS, HIGH);
    SPI.endTransaction();
    lv_display_flush_ready(disp);
}

// ── LVGL draw buffers ─────────────────────────────────────────────────────────
// After LV_DISPLAY_ROTATION_270 the logical display is 428 wide × 142 tall.
static const uint32_t LV_BUF_ROWS  = 40;
static const uint32_t LV_BUF_BYTES = 428 * LV_BUF_ROWS * sizeof(uint16_t);
static uint8_t *lv_buf1 = nullptr;
static uint8_t *lv_buf2 = nullptr;

static uint32_t lv_tick_cb() { return (uint32_t)millis(); }

static constexpr int32_t HOME_LEVEL_MAX = 11;
static constexpr int32_t HOME_PATH_LAST = 25; // 12 first levels + 3 dead detents + 11 second levels
static bool home_back_first = true;
static bool home_path_synced = false;
static int32_t home_path_pos = 0;
static uint32_t home_last_activity_ms = 0;

static int32_t home_led_level(bool front_led) {
    const uint8_t brightness = front_led ? led_manager_get_front() : led_manager_get_back();
    return (int32_t)(((uint32_t)brightness * HOME_LEVEL_MAX + 127U) / 255U);
}

static void set_home_led_level(bool front_led, int32_t level) {
    if (level < 0) level = 0;
    if (level > HOME_LEVEL_MAX) level = HOME_LEVEL_MAX;
    const uint8_t next = (uint8_t)((level * 255 + (HOME_LEVEL_MAX / 2)) / HOME_LEVEL_MAX);
    const bool was_enabled = front_led ? led_manager_is_front_on() : led_manager_is_back_on();

    if (front_led) {
        led_manager_set_front(next);
        if ((next > 0) != was_enabled) led_manager_toggle_front();
    } else {
        led_manager_set_back(next);
        if ((next > 0) != was_enabled) led_manager_toggle_back();
    }
}

static void sync_home_path_position() {
    home_path_pos = home_led_level(home_back_first); // first channel: rear normally, front when flipped
    home_path_synced = true;
}

static void move_home_leds(int32_t delta) {
    if (!home_path_synced) sync_home_path_position();
    const bool first_is_back = home_back_first;

    while (delta != 0) {
        const int32_t step = (delta > 0) ? 1 : -1;
        int32_t next_pos = home_path_pos + step;
        if (next_pos < 0 || next_pos > HOME_PATH_LAST) break;

        // Entering the second strip continues from its current level instead of resetting it.
        if (step > 0 && home_path_pos < 15 && next_pos >= 15) {
            const int32_t second_level = home_led_level(!first_is_back);
            next_pos = 14 + second_level + 1;
            if (next_pos > HOME_PATH_LAST) next_pos = HOME_PATH_LAST;
        }

        home_path_pos = next_pos;
        delta -= step;

        if (home_path_pos <= HOME_LEVEL_MAX) {
            set_home_led_level(first_is_back, home_path_pos);
        } else if (home_path_pos >= 15) {
            set_home_led_level(!first_is_back, home_path_pos - 14);
        }
    }
}

static void flip_home_leds_and_order() {
    const int32_t front_level = home_led_level(true);
    const int32_t back_level = home_led_level(false);
    set_home_led_level(true, back_level);
    set_home_led_level(false, front_level);
    home_back_first = !home_back_first;
    sync_home_path_position();
}



void setup() {
    Serial.begin(115200);
    delay(500);

    // 1. NVS — before anything reads settings
    storage_manager_init();

    // 2. Audio + SD — initialises the shared SPI bus (calls SPI.begin internally)
    audio_manager_set_volume(storage_manager_get().alarm_volume);
    audio_manager_init();

    // 3. Display GPIO + reset
    pinMode(PIN_TFT_DC,  OUTPUT);
    pinMode(PIN_TFT_CS,  OUTPUT);
    pinMode(PIN_TFT_RES, OUTPUT);
    pinMode(PIN_SD_CS,   OUTPUT);

    // Keep SD deselected while talking to the display on shared SPI.
    digitalWrite(PIN_SD_CS, HIGH);
    digitalWrite(PIN_TFT_CS, HIGH);

    digitalWrite(PIN_TFT_RES, HIGH);
    delay(100);
    digitalWrite(PIN_TFT_RES, LOW);
    delay(120);
    digitalWrite(PIN_TFT_RES, HIGH);
    delay(120);

    display_backlight_init();
    brightness_manager_init();

    // 4. LVGL
    lv_init();
    lv_tick_set_cb(lv_tick_cb);

    // Prefer internal SRAM for draw buffers: software text blending and the
    // blocking SPI FIFO copy run far faster from internal RAM than octal PSRAM.
    lv_buf1 = (uint8_t *)heap_caps_malloc(LV_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    lv_buf2 = (uint8_t *)heap_caps_malloc(LV_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!lv_buf1 || !lv_buf2) {
        heap_caps_free(lv_buf1); heap_caps_free(lv_buf2);
        lv_buf1 = (uint8_t *)heap_caps_malloc(LV_BUF_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        lv_buf2 = (uint8_t *)heap_caps_malloc(LV_BUF_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!lv_buf1 || !lv_buf2) {
        heap_caps_free(lv_buf1); heap_caps_free(lv_buf2);
        lv_buf1 = (uint8_t *)malloc(LV_BUF_BYTES);
        lv_buf2 = (uint8_t *)malloc(LV_BUF_BYTES);
    }

    // NV3007: native portrait 142×428, 14px y-gap, rotated 270° → landscape 428×142
    lv_display_t *lv_disp = lv_nv3007_create(142, 428, LV_LCD_FLAG_NONE,
                                               nv3007_send_cmd, nv3007_send_color);
    lv_nv3007_set_gap(lv_disp, NV3007_GAP_X, NV3007_GAP_Y);
    lv_display_set_rotation(lv_disp, LV_DISPLAY_ROTATION_90);
#if NV3007_COLOR_SWAPPED
    lv_display_set_color_format(lv_disp, LV_COLOR_FORMAT_RGB565_SWAPPED);
#else
    lv_display_set_color_format(lv_disp, LV_COLOR_FORMAT_RGB565);
#endif
#if NV3007_USE_INVERT
    lv_nv3007_set_invert(lv_disp, true);
#endif
    lv_display_set_buffers(lv_disp, lv_buf1, lv_buf2, LV_BUF_BYTES,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);

    Serial.printf("Display: gap=(%u,%u), invert=%d, swapped=%d\n",
                  (unsigned)NV3007_GAP_X, (unsigned)NV3007_GAP_Y,
                  (int)NV3007_USE_INVERT, (int)NV3007_COLOR_SWAPPED);

    // 5. I2C peripherals
    rtc_manager_init();
    sensor_manager_init();
    tap_manager_init();

    // 6. LEDs — always boot off; only hue/sat colours are restored from NVS
    {
        AppSettings &s = storage_manager_get();
        led_manager_init(0, 0,
                         false, false,
                         s.led1_hue, s.led1_sat,
                         s.led2_hue, s.led2_sat);
    }

    // 7. Input
    input_manager_init();

    // 8. Main screen
    ui_main_screen_init();
    settings_menu_init(ui_main_screen_get_screen());
    alarm_manager_init();
    lv_screen_load(ui_main_screen_get_screen());
    ui_main_screen_update();

    Serial.println("Boot OK");
}

#if AUDIO_DEBUG_TIMING
static uint32_t dbg_last_loop_start_ms = 0;
static void debug_log_lv_task_handler() {
    const uint32_t start_us = micros();
    lv_task_handler();
    const uint32_t duration_us = micros() - start_us;
    if (duration_us > 8000) {
        Serial.printf("[lv_task_handler] took %luus\n", (unsigned long)duration_us);
    }
}
#endif

void loop() {
#if AUDIO_DEBUG_TIMING
    {
        const uint32_t now_ms = millis();
        const uint32_t gap_ms = now_ms - dbg_last_loop_start_ms;
        if (gap_ms > 15) {
            Serial.printf("[loop] gap=%lums\n", (unsigned long)gap_ms);
        }
        dbg_last_loop_start_ms = now_ms;
    }
#endif
    input_manager_update();
    audio_manager_loop();

    static int32_t last_encoder_count = 0;
    const int32_t encoder_count = input_manager_get_encoder_count();
    const int32_t encoder_delta = encoder_count - last_encoder_count;
    last_encoder_count = encoder_count;

    const bool encoder_pressed = input_manager_button_pressed(INPUT_BUTTON_ENCODER);
    const bool cancel_pressed = input_manager_button_pressed(INPUT_BUTTON_CANCEL);
    const bool accept_pressed = input_manager_button_pressed(INPUT_BUTTON_ACCEPT);
    const bool encoder_held = input_manager_button_held(INPUT_BUTTON_ENCODER);
    const bool cancel_held = input_manager_button_held(INPUT_BUTTON_CANCEL);
    const bool accept_held = input_manager_button_held(INPUT_BUTTON_ACCEPT);
    const bool any_button_held = encoder_held || cancel_held || accept_held;
    const bool user_input = (encoder_delta != 0) || encoder_pressed || cancel_pressed || accept_pressed ||
                            any_button_held;

    static bool home_hold_active = false;
    static bool home_hold_consumed = false;
    static bool was_home = false;

    if (user_input) led_manager_note_user_input();

    // Any encoder rotation during the post-dismiss fade hands control back to the user.
    if (encoder_delta != 0) alarm_manager_cancel_dismiss_fade();

    static uint32_t last_alarm_check_ms = 0;
    if (millis() - last_alarm_check_ms >= 1000) {
        last_alarm_check_ms = millis();
        alarm_manager_check_trigger();
    }

    if (alarm_manager_is_alarm_active() || alarm_manager_is_alarm_screen_visible()) {
        home_hold_active = false;
        home_hold_consumed = false;
        was_home = false;
        alarm_manager_update(any_button_held, false);
        brightness_manager_update();
#if AUDIO_DEBUG_TIMING
        debug_log_lv_task_handler();
#else
        lv_task_handler();
#endif
        delay(5);
        return;
    }

    if (settings_menu_is_home()) {
        const uint32_t now_ms = millis();
        if (!was_home) {
            was_home = true;
            home_path_synced = false;
            home_last_activity_ms = now_ms;
        }
        if (user_input) brightness_manager_note_home_input();
        if (encoder_delta != 0 || encoder_held || encoder_pressed) home_last_activity_ms = now_ms;
        if ((uint32_t)(now_ms - home_last_activity_ms) >= 60000UL && !home_back_first) {
            home_back_first = true;
            sync_home_path_position();
        }

        if (encoder_delta != 0) move_home_leds(encoder_delta);

        // A short release flips levels/order; holding for 500 ms opens Settings instead.
        if (encoder_held) {
            if (!home_hold_active) {
                home_hold_active = true;
                home_hold_consumed = false;
            }
            if (!home_hold_consumed && input_manager_button_hold_ms(INPUT_BUTTON_ENCODER) >= 500) {
                home_hold_consumed = true;
                home_hold_active = false;
                if (!alarm_manager_is_alarm_active() && !alarm_manager_is_alarm_screen_visible()) {
                    settings_menu_open_main();
                }
            }
        } else if (home_hold_active) {
            if (!home_hold_consumed) flip_home_leds_and_order();
            home_hold_active = false;
            home_hold_consumed = false;
            home_last_activity_ms = now_ms;
        }
    } else {
        was_home = false;
        home_hold_active = false;
        home_hold_consumed = false;
        settings_menu_handle_inputs(encoder_delta, encoder_pressed, cancel_pressed, accept_pressed);
    }

    if (tap_manager_update()) {
        brightness_manager_note_home_input();
    }

    brightness_manager_update();
    alarm_manager_update(any_button_held, false);
    led_manager_update();

    static uint32_t last_sec = 0;
    if (settings_menu_is_home() && (millis() - last_sec >= 1000)) {
        last_sec = millis();
        ui_main_screen_update();
    }

#if AUDIO_DEBUG_TIMING
    debug_log_lv_task_handler();
#else
    lv_task_handler();
#endif
    delay(2);
}
