#pragma once

// =============================================================================
// Pin Definitions — Alarm_clock_mini_v2.1
// Generated from pin_definitions.csv
// =============================================================================

// ── Display (NV3007, FSPI, 142×428 portrait / 428×142 landscape) ──────────────
#define PIN_TFT_BLK     9    // Backlight PWM
#define PIN_TFT_RES     14   // Reset
#define PIN_TFT_DC      13   // Data/Command
#define PIN_TFT_CS      12   // Chip Select
#define PIN_TFT_MOSI    10   // MOSI / SDA (shared with SD)
#define PIN_TFT_SCK     11   // SCK / CLK  (shared with SD)

// ── SD Card (shared FSPI bus) ─────────────────────────────────────────────────
#define PIN_SD_MISO     18
#define PIN_SD_CS       38

// ── I2C — Wire1 (RTC, AHT20, BMP280) ─────────────────────────────────────────
#define PIN_I2C_SDA     47
#define PIN_I2C_SCL     48

// ── I2S Audio (MAX98357A) ─────────────────────────────────────────────────────
#define PIN_I2S_BCLK    41
#define PIN_I2S_LRCLK   42
#define PIN_I2S_DOUT    21

// ── LED Channels (WS2812B addressable, LiteLED RMT driver, DIN) ──────────────
#define PIN_LED_FRONT   16   // LED1 strip data-in
#define PIN_LED_BACK    4   // LED2 strip data-in
#define LED_STRIP_COUNT 40    // pixels per strip

// ── Light Sensor (LDR — ADC) ─────────────────────────────────────────────────
#define PIN_LDR         15

// ── Single rotary encoder + three buttons ─────────────────────────────────────
// The encoder uses the former Encoder 2 channel; TX on the board is GPIO 43.
#define PIN_ENCODER_A       2
#define PIN_ENCODER_B       1
#define PIN_ENCODER_BTN     43  // TX — active LOW, internal pullup
#define PIN_BTN_CANCEL      39  // Left button — active LOW, internal pullup
#define PIN_BTN_ACCEPT      40  // Right button — active LOW, internal pullup
