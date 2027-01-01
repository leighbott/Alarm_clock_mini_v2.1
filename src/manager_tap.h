#pragma once

// MPU6050 bump-to-boost via 3-axis acceleration change detection.
// Shares Wire1 (SDA=47, SCL=48); auto-detects MPU6050 at 0x69 or 0x68 (AD0).
// No INT pin wire is required.

void tap_manager_init();            // call after rtc_manager_init() so Wire1 is up
void tap_manager_apply_settings();  // re-apply threshold / enable from AppSettings
bool tap_manager_update();          // returns true once per debounced tap (call in loop)
