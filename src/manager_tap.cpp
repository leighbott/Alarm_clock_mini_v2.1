#include "manager_tap.h"
#include "manager_storage.h"
#include "pins_config.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>

namespace {

uint8_t g_mpu_addr = 0x69; // probed at init: 0x69 (AD0 high) or 0x68 (AD0 low)
constexpr uint8_t REG_CONFIG     = 0x1A;
constexpr uint8_t REG_ACCEL_CFG  = 0x1C;
constexpr uint8_t REG_ACCEL_XOUT = 0x3B;
constexpr uint8_t REG_INT_PIN    = 0x37;
constexpr uint8_t REG_INT_ENABLE = 0x38;
constexpr uint8_t REG_INT_STATUS = 0x3A;
constexpr uint8_t REG_WHO_AM_I   = 0x75;
constexpr uint8_t REG_PWR_MGMT1  = 0x6B;

bool g_ready = false;
uint32_t g_last_trigger_ms = 0;
bool g_has_triggered = false;
uint32_t g_last_poll_ms = 0;
bool g_baseline_valid = false;
float g_base_x = 0.0f, g_base_y = 0.0f, g_base_z = 0.0f;

bool write_reg(uint8_t reg, uint8_t value) {
    Wire1.beginTransmission(g_mpu_addr);
    Wire1.write(reg);
    Wire1.write(value);
    return Wire1.endTransmission() == 0;
}

bool read_reg(uint8_t reg, uint8_t &value) {
    Wire1.beginTransmission(g_mpu_addr);
    Wire1.write(reg);
    if (Wire1.endTransmission(false) != 0) return false;
    if (Wire1.requestFrom(g_mpu_addr, (uint8_t)1, true) != 1) return false;
    value = (uint8_t)Wire1.read();
    return true;
}

bool read_accel(int16_t &ax, int16_t &ay, int16_t &az) {
    Wire1.beginTransmission(g_mpu_addr);
    Wire1.write(REG_ACCEL_XOUT);
    if (Wire1.endTransmission(false) != 0) return false;
    if (Wire1.requestFrom(g_mpu_addr, (uint8_t)6, true) != 6) return false;
    ax = (int16_t)((Wire1.read() << 8) | Wire1.read());
    ay = (int16_t)((Wire1.read() << 8) | Wire1.read());
    az = (int16_t)((Wire1.read() << 8) | Wire1.read());
    return true;
}

void clear_pending_irq() {
    uint8_t status = 0;
    read_reg(REG_INT_STATUS, status);
}

} // namespace

void tap_manager_apply_settings() {
    if (!g_ready) return;
    // Bump detection is done in software from accelerometer deltas, so the
    // MPU's motion-interrupt generator is left disabled to avoid stale flags.
    write_reg(REG_INT_ENABLE, 0x00);
    clear_pending_irq();
}

void tap_manager_init() {
    Wire1.setTimeOut(50);

    uint8_t who = 0;
    bool found = false;
    for (uint8_t addr : {0x69, 0x68}) {
        g_mpu_addr = addr;
        if (read_reg(REG_WHO_AM_I, who) && who != 0x00 && who != 0xFF) {
            found = true;
            break;
        }
    }
    if (!found) {
        Serial.println("Tap: MPU6050 not found at 0x69 or 0x68 (check wiring/AD0)");
        g_ready = false;
        return;
    }

    // Wake sensor, ~94 Hz DLPF so short tap spikes pass through, +/-2g accel range.
    write_reg(REG_PWR_MGMT1, 0x00);
    delay(10);
    write_reg(REG_CONFIG, 0x02);
    write_reg(REG_ACCEL_CFG, 0x00);
    write_reg(REG_INT_PIN, 0x00);

    g_ready = true;
    tap_manager_apply_settings();
    Serial.printf("Tap: MPU6050 OK at 0x%02X (WHO_AM_I=0x%02X)\n", g_mpu_addr, who);
}

bool tap_manager_update() {
    if (!g_ready) return false;

    const AppSettings &settings = storage_manager_get();
    const uint32_t now = millis();
    if ((uint32_t)(now - g_last_poll_ms) < 10U) return false; // sample at 100 Hz
    g_last_poll_ms = now;

    int16_t raw_x, raw_y, raw_z;
    if (!read_accel(raw_x, raw_y, raw_z)) return false;

    const float x = (float)raw_x, y = (float)raw_y, z = (float)raw_z;
    if (!g_baseline_valid) {
        g_base_x = x; g_base_y = y; g_base_z = z;
        g_baseline_valid = true;
        return false;
    }

    // Peak deviation from a slowly adapting baseline (1g = 16384 LSB at +/-2g).
    const float dx = x - g_base_x;
    const float dy = y - g_base_y;
    const float dz = z - g_base_z;
    const float delta = sqrtf(dx * dx + dy * dy + dz * dz);

    // Sensitivity 1..20 maps to ~4000..400 LSB (~240mg..24mg) bump threshold.
    uint8_t sens = constrain(settings.tap_sensitivity, 1, 20);
    const float threshold_lsb = 4200.0f - (float)(sens - 1) * 200.0f;
    const bool bump = settings.tap_boost_enabled && delta >= threshold_lsb;

    // Track orientation changes slowly when quiet; freeze baseline during a bump.
    if (!bump) {
        constexpr float alpha = 0.02f;
        g_base_x += alpha * (x - g_base_x);
        g_base_y += alpha * (y - g_base_y);
        g_base_z += alpha * (z - g_base_z);
    }

    if (!bump) return false;
    if (g_has_triggered && (uint32_t)(now - g_last_trigger_ms) < settings.tap_debounce_ms) {
        return false;
    }

    g_has_triggered = true;
    g_last_trigger_ms = now;
    Serial.printf("Tap: bump detected (delta=%.0f LSB, sens=%u)\n", delta, sens);
    return true;
}

