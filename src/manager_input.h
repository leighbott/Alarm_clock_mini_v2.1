#pragma once

#include <stdint.h>

enum InputButton : uint8_t {
    INPUT_BUTTON_ENCODER = 0,
    INPUT_BUTTON_CANCEL,
    INPUT_BUTTON_ACCEPT,
    INPUT_BUTTON_COUNT,
};

void input_manager_init();
void input_manager_update();

// Half-quadrature counts divided to physical detents.
int32_t input_manager_get_encoder_count();

// Single-shot press event, cleared on read.
bool input_manager_button_pressed(InputButton button);
bool input_manager_button_held(InputButton button);
uint32_t input_manager_button_hold_ms(InputButton button);
