#include "manager_input.h"
#include "pins_config.h"

#include <Arduino.h>
#include <ESP32Encoder.h>

static ESP32Encoder encoder;

struct ButtonState {
    uint8_t pin;
    bool last_raw;
    bool pressed_flag;
    bool held;
    uint32_t press_time;
    uint32_t pending_since_ms;
    bool pending_level;
};

static ButtonState buttons[INPUT_BUTTON_COUNT] = {
    { PIN_ENCODER_BTN, true, false, false, 0, 0, false },
    { PIN_BTN_CANCEL,  true, false, false, 0, 0, false },
    { PIN_BTN_ACCEPT,  true, false, false, 0, 0, false },
};

static constexpr uint32_t DEBOUNCE_MS = 20;
static constexpr int32_t ENCODER_DIRECTION = 1; // Change to -1 if physical rotation is reversed.

static void update_button(ButtonState &b) {
    const bool raw = (digitalRead(b.pin) == LOW); // active LOW

    if (raw == b.last_raw) {
        b.pending_since_ms = 0;
        b.held = b.last_raw;
        return;
    }

    if (b.pending_since_ms == 0 || b.pending_level != raw) {
        b.pending_level = raw;
        b.pending_since_ms = millis();
        return;
    }

    if ((uint32_t)(millis() - b.pending_since_ms) >= DEBOUNCE_MS) {
        b.last_raw = raw;
        b.pending_since_ms = 0;
        if (raw) {
            b.pressed_flag = true;
            b.press_time = millis();
        }
    }

    b.held = b.last_raw;
}

void input_manager_init() {
    ESP32Encoder::useInternalWeakPullResistors = puType::up;
    encoder.attachHalfQuad(PIN_ENCODER_A, PIN_ENCODER_B);
    encoder.setCount(0);

    for (ButtonState &button : buttons) {
        pinMode(button.pin, INPUT_PULLUP);
        const bool released = (digitalRead(button.pin) == HIGH);
        button.last_raw = !released;
        button.held = button.last_raw;
    }
}

void input_manager_update() {
    for (ButtonState &button : buttons) update_button(button);
}

int32_t input_manager_get_encoder_count() {
    return ((int32_t)encoder.getCount() / 2) * ENCODER_DIRECTION;
}

bool input_manager_button_pressed(InputButton button) {
    ButtonState &b = buttons[button];
    if (!b.pressed_flag) return false;
    b.pressed_flag = false;
    return true;
}

bool input_manager_button_held(InputButton button) {
    return buttons[button].held;
}

uint32_t input_manager_button_hold_ms(InputButton button) {
    const ButtonState &b = buttons[button];
    return b.held ? (uint32_t)(millis() - b.press_time) : 0;
}
