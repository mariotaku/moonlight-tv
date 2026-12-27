#include "input_gamepad.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <SDL_version.h>
#include <Limelight.h>
#include <assert.h>

#include "logging.h"
#include "app_input.h"
#if FEATURE_GAMEPAD_TOUCHPAD_GRAB
#include "gamepad_touchpad.h"
#endif

static int new_gamepad_state_index(app_input_t *input, SDL_GameController *controller);

static short next_gamepad_gs_id(app_input_t *input);

static bool is_same_gamepad(const app_gamepad_state_t *state, SDL_GameController *controller);

bool app_input_init_gamepad(app_input_t *input, int device_index) {
    SDL_JoystickGUID guid = SDL_JoystickGetDeviceGUID(device_index);
    char guidstr[33];
    SDL_JoystickGetGUIDString(guid, guidstr, 33);
    const char *name = SDL_JoystickNameForIndex(device_index);
    if (SDL_IsGameController(device_index)) {
        SDL_GameController *controller = SDL_GameControllerOpen(device_index);
        if (!controller) {
            commons_log_error("Input", "Could not open gamecontroller %i. GUID: %s, error: %s", device_index, guidstr,
                              SDL_GetError());
            return false;
        }

        app_gamepad_state_t *state = app_input_gamepad_state_init(input, controller);
        if (state == NULL) {
            SDL_GameControllerClose(controller);
            return false;
        }
        assert(state->gs_id >= 0);
#if FEATURE_GAMEPAD_TOUCHPAD_GRAB
        // Keep the platform's input stack away from the controller touchpad, so it
        // can't consume swipes as system gestures. SDL's own touchpad events are
        // unaffected.
        state->touchpad = gamepad_touchpad_grab(controller);
#endif
        input->activeGamepadMask |= 1 << state->gs_id;
        input->gamepads_count++;
        return true;
    } else {
        commons_log_warn("Input", "Unrecognized game controller %s. GUID: %s", name, guidstr);
    }
    return false;
}

void app_input_close_gamepad(app_input_t *input, SDL_JoystickID sdl_id) {
    app_gamepad_state_t *state = app_input_gamepad_state_by_instance_id(input, sdl_id);
    if (!state) {
        return;
    }
    assert(state->gs_id >= 0);
    if (!state->controller) {
        commons_log_warn("Input", "Could not find gamecontroller %i: %s", sdl_id, SDL_GetError());
        return;
    }
    // Reduce number of connected gamepads
    input->gamepads_count--;
    // Remove gamepad mask
    input->activeGamepadMask &= ~(1 << state->gs_id);
#if !SDL_VERSION_ATLEAST(2, 0, 9)
    if (state->haptic) {
        SDL_HapticClose(state->haptic);
    }
#endif
#if FEATURE_GAMEPAD_TOUCHPAD_GRAB
    gamepad_touchpad_release(state->touchpad);
    state->touchpad = NULL;
#endif
    SDL_GameControllerClose(state->controller);
    commons_log_info("Input", "Controller #%d disconnected, sdl_id: %d", state->gs_id, sdl_id);
    app_input_gamepad_state_deinit(state);
}

app_gamepad_state_t *app_input_gamepad_state_init(app_input_t *input, SDL_GameController *controller) {
    int index = new_gamepad_state_index(input, controller);
    if (index < 0) {
        return NULL;
    }
    app_gamepad_state_t *state = &input->gamepads[index];
    if (state->gs_id < 0) {
        short gsId = next_gamepad_gs_id(input);
        if (gsId < 0) {
            return NULL;
        }
        state->gs_id = gsId;
    }
    SDL_Joystick *joystick = SDL_GameControllerGetJoystick(controller);
    SDL_JoystickID sdl_id = SDL_JoystickInstanceID(joystick);

    SDL_Haptic *haptic = SDL_HapticOpenFromJoystick(joystick);
    unsigned int haptic_bits = SDL_HapticQuery(haptic);
    commons_log_debug("Input", "Controller #%d has supported haptic bits: %x", state->gs_id, haptic_bits);
    if (haptic && (haptic_bits & SDL_HAPTIC_LEFTRIGHT) == 0) {
        SDL_HapticClose(haptic);
        haptic = NULL;
    }
    state->instance_id = sdl_id;
    state->controller = controller;
    state->guid = SDL_JoystickGetGUID(joystick);
#if SDL_VERSION_ATLEAST(2, 0, 14)
    const char *serial = SDL_JoystickGetSerial(joystick);
    state->serial_crc = serial != NULL ? SDL_crc32(0, (const void *) serial, strlen(serial)) : 0;
#endif
#if SDL_VERSION_ATLEAST(2, 0, 12)
    SDL_GameControllerSetPlayerIndex(controller, state->gs_id);
#endif
#if !SDL_VERSION_ATLEAST(2, 0, 9)
    state->haptic = haptic;
    state->haptic_effect_id = -1;
#endif
    commons_log_info("Input", "Controller #%d (%s) connected", state->gs_id,
                     SDL_JoystickName(joystick));
    return state;
}

void app_input_gamepad_state_deinit(app_gamepad_state_t *state) {
    short gsId = state->gs_id;
    SDL_JoystickGUID guid = state->guid;
    uint32_t serialCrc = state->serial_crc;
    memset(state, 0, sizeof(app_gamepad_state_t));
    // Set to invalid ID so it can be reused
    state->instance_id = -1;
    // Restore the ID so if the same controller is reconnected it will be assigned the same ID
    state->gs_id = gsId;
    state->guid = guid;
    state->serial_crc = serialCrc;
}

app_gamepad_state_t *app_input_gamepad_state_by_index(app_input_t *input, int index) {
    if (index < 0 || index >= input->max_num_gamepads || input->gamepads[index].instance_id == -1) {
        return NULL;
    }
    return &input->gamepads[index];
}

app_gamepad_state_t *app_input_gamepad_state_by_instance_id(app_input_t *input, SDL_JoystickID instance_id) {
    for (short i = 0; i < (short) input->max_num_gamepads; i++) {
        app_gamepad_state_t *gamepad = &input->gamepads[i];
        if (gamepad->instance_id == instance_id) {
            return gamepad;
        }
    }
    return NULL;
}

int app_input_get_gamepads_count(app_input_t *input) {
    return (int) input->gamepads_count;
}

short app_input_get_max_gamepads(app_input_t *input) {
    return (short) input->max_num_gamepads;
}

short app_input_gamepads_mask(app_input_t *input) {
    return input->activeGamepadMask;
}

// SDL's DualSense effect payload (USB/Bluetooth framing and CRC belong to SDL).
typedef struct dualsense_output_report_t {
    uint8_t valid_flag0;
    uint8_t valid_flag1;
    uint8_t motor_right;
    uint8_t motor_left;
    uint8_t reserved[4];
    uint8_t mute_button_led;
    uint8_t power_save_control;
    uint8_t right_trigger_effect_type;
    uint8_t right_trigger_effect[DS_EFFECT_PAYLOAD_SIZE];
    uint8_t left_trigger_effect_type;
    uint8_t left_trigger_effect[DS_EFFECT_PAYLOAD_SIZE];
    uint8_t reserved2[6];
    uint8_t valid_flag2;
    uint8_t reserved3[2];
    uint8_t lightbar_setup;
    uint8_t led_brightness;
    uint8_t player_leds;
    uint8_t lightbar_red;
    uint8_t lightbar_green;
    uint8_t lightbar_blue;
} dualsense_output_report_t;

_Static_assert(sizeof(dualsense_output_report_t) == 47, "SDL DualSense effect size");
_Static_assert(offsetof(dualsense_output_report_t, right_trigger_effect_type) == 10, "Right trigger offset");
_Static_assert(offsetof(dualsense_output_report_t, left_trigger_effect_type) == 21, "Left trigger offset");

static app_gamepad_state_t *gamepad_state_by_gs_id(app_input_t *input, unsigned short gs_id) {
    for (short i = 0, j = app_input_get_max_gamepads(input); i < j; i++) {
        app_gamepad_state_t *state = &input->gamepads[i];
        if (state->instance_id != -1 && state->controller != NULL && state->gs_id == (short) gs_id) {
            return state;
        }
    }
    return NULL;
}

bool app_input_gamepad_is_dualsense(SDL_GameController *controller) {
    if (controller == NULL) {
        return false;
    }
#if SDL_VERSION_ATLEAST(2, 0, 14)
    if (SDL_GameControllerGetType(controller) == SDL_CONTROLLER_TYPE_PS5) {
        return true;
    }
#endif
#if SDL_VERSION_ATLEAST(2, 0, 6)
    if (SDL_GameControllerGetVendor(controller) == 0x054c) {
        uint16_t product = SDL_GameControllerGetProduct(controller);
        if (product == 0x0ce6 || product == 0x0df2) {
            return true;
        }
    }
#endif
    return false;
}

void app_input_gamepad_rumble(app_input_t *input, unsigned short controller_id,
                              unsigned short low_freq_motor, unsigned short high_freq_motor) {
    app_gamepad_state_t *state = gamepad_state_by_gs_id(input, controller_id);
    if (state == NULL) {
        return;
    }

#if SDL_VERSION_ATLEAST(2, 0, 9)
    SDL_GameControllerRumble(state->controller, low_freq_motor, high_freq_motor, SDL_HAPTIC_INFINITY);
#else
    SDL_Haptic *haptic = state->haptic;
    if (!haptic) {
        return;
    }

    if (state->haptic_effect_id >= 0) {
        SDL_HapticDestroyEffect(haptic, state->haptic_effect_id);
    }

    if (low_freq_motor == 0 && high_freq_motor == 0) {
        return;
    }

    SDL_HapticEffect effect;
    SDL_memset(&effect, 0, sizeof(effect));
    effect.type = SDL_HAPTIC_LEFTRIGHT;
    effect.leftright.length = SDL_HAPTIC_INFINITY;

    // SDL haptics range from 0-32767 but XInput uses 0-65535, so divide by 2 to correct for SDL's scaling
    effect.leftright.large_magnitude = low_freq_motor / 2;
    effect.leftright.small_magnitude = high_freq_motor / 2;

    state->haptic_effect_id = SDL_HapticNewEffect(haptic, &effect);
    if (state->haptic_effect_id >= 0) {
        SDL_HapticRunEffect(haptic, state->haptic_effect_id, 1);
    }
#endif
}


void app_input_gamepad_rumble_triggers(app_input_t *input, unsigned short controllerNumber, unsigned short leftTrigger,
                                       unsigned short rightTrigger) {
#if SDL_VERSION_ATLEAST(2, 0, 14)
    app_gamepad_state_t *state = gamepad_state_by_gs_id(input, controllerNumber);
    if (state == NULL) {
        return;
    }
    SDL_GameControllerRumbleTriggers(state->controller, leftTrigger, rightTrigger, SDL_HAPTIC_INFINITY);
#else
    (void) input;
    (void) controllerNumber;
    (void) leftTrigger;
    (void) rightTrigger;
#endif
}

void app_input_gamepad_set_motion_event_state(app_input_t *input, unsigned short controllerNumber, uint8_t motionType,
                                              uint16_t reportRateHz) {
#if SDL_VERSION_ATLEAST(2, 0, 14)
    app_gamepad_state_t *gamepad = gamepad_state_by_gs_id(input, controllerNumber);
    if (gamepad == NULL) {
        return;
    }
    SDL_SensorType sensor_type = SDL_SENSOR_INVALID;
    switch (motionType) {
        case LI_MOTION_TYPE_ACCEL:
            sensor_type = SDL_SENSOR_ACCEL;
            gamepad->accelState.periodMs = reportRateHz > 0 ? 1000 / reportRateHz : 0;
            break;
        case LI_MOTION_TYPE_GYRO:
            sensor_type = SDL_SENSOR_GYRO;
            gamepad->gyroState.periodMs = reportRateHz > 0 ? 1000 / reportRateHz : 0;
            break;
        default:
            break;
    }
    if (sensor_type == SDL_SENSOR_INVALID) {
        return;
    }
    SDL_GameControllerSetSensorEnabled(gamepad->controller, sensor_type, reportRateHz > 0 ? SDL_TRUE : SDL_FALSE);
    commons_log_info("Input", "Setting motion event state for controller %d, motionType: %d, reportRateHz: %d",
                     controllerNumber, motionType, reportRateHz);
#else
    (void) input;
    (void) controllerNumber;
    (void) motionType;
    (void) reportRateHz;
#endif
}


void app_input_gamepad_set_controller_led(app_input_t *input, unsigned short controllerNumber, uint8_t r, uint8_t g,
                                          uint8_t b) {
#if SDL_VERSION_ATLEAST(2, 0, 14)
    app_gamepad_state_t *state = gamepad_state_by_gs_id(input, controllerNumber);
    if (state == NULL) {
        return;
    }
    SDL_GameControllerSetLED(state->controller, r, g, b);
#else
    (void) input;
    (void) controllerNumber;
    (void) r;
    (void) g;
    (void) b;
#endif
}

void app_input_gamepad_set_adaptive_triggers(app_input_t *input, unsigned short controllerNumber, uint8_t eventFlags,
                                             uint8_t typeLeft, uint8_t typeRight, const uint8_t *left,
                                             const uint8_t *right) {
#if SDL_VERSION_ATLEAST(2, 0, 16)
    if (left == NULL || right == NULL) {
        return;
    }
    app_gamepad_state_t *state = gamepad_state_by_gs_id(input, controllerNumber);
    if (state == NULL || !app_input_gamepad_is_dualsense(state->controller)) {
        return;
    }
    dualsense_output_report_t report;
    SDL_memset(&report, 0, sizeof(report));
    report.valid_flag0 = eventFlags & (DS_EFFECT_RIGHT_TRIGGER | DS_EFFECT_LEFT_TRIGGER);
    report.right_trigger_effect_type = typeRight;
    SDL_memcpy(report.right_trigger_effect, right, sizeof(report.right_trigger_effect));
    report.left_trigger_effect_type = typeLeft;
    SDL_memcpy(report.left_trigger_effect, left, sizeof(report.left_trigger_effect));
    // Apollo Extended carries the five-bit player LED mask in left[0] when
    // event flag 0x80 is set.
    if ((eventFlags & 0x80u) != 0) {
        report.valid_flag2 = 0x01;
        report.player_leds = left[0] & 0x1fu;
    }
    int rc = SDL_GameControllerSendEffect(state->controller, &report, sizeof(report));
    commons_log_debug("Input", "DualSense adaptive triggers controller %u flags 0x%x types %u/%u rc %d",
                      controllerNumber, eventFlags, typeLeft, typeRight, rc);
#else
    (void) input;
    (void) controllerNumber;
    (void) eventFlags;
    (void) typeLeft;
    (void) typeRight;
    (void) left;
    (void) right;
#endif
}

int new_gamepad_state_index(app_input_t *input, SDL_GameController *controller) {
    int index = -1;
    for (short i = 0, j = app_input_get_max_gamepads(input); i < j; i++) {
        if (input->gamepads[i].instance_id != -1) {
            continue;
        }
        if (index == -1) {
            index = i;
        }
        if (is_same_gamepad(&input->gamepads[i], controller)) {
            return i;
        }
    }
    return index;
}

static short next_gamepad_gs_id(app_input_t *input) {
    for (short i = 0, j = app_input_get_max_gamepads(input); i < j; i++) {
        if ((input->activeGamepadMask & (1 << i)) == 0) {
            return i;
        }
    }
    return -1;
}

static bool is_same_gamepad(const app_gamepad_state_t *state, SDL_GameController *controller) {
    SDL_Joystick *joystick = SDL_GameControllerGetJoystick(controller);
    SDL_JoystickGUID guid = SDL_JoystickGetGUID(joystick);
    if (memcmp(&state->guid, &guid, sizeof(SDL_JoystickGUID)) != 0) {
        return false;
    }
#if SDL_VERSION_ATLEAST(2, 0, 14)
    const char *serial = SDL_JoystickGetSerial(joystick);
    if (serial == NULL) {
        return state->serial_crc == 0;
    }
    return state->serial_crc == SDL_crc32(0, (const void *) serial, strlen(serial));
#else
    return false;
#endif
}