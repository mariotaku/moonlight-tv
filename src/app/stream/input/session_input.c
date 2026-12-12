/*
 * Copyright (c) 2023 Ningyuan Li <https://github.com/mariotaku>.
 * 
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "session_input.h"
#include "stream/session.h"
#include "stream/session_priv.h"
#include "session_evmouse.h"

#if TARGET_WEBOS
#include "app.h"
#include "platform/webos/keyboard_evdev.h"
#endif

/* Pointer travel, in host pixels, for a finger swept across the full width of the
 * touchpad at 100% sensitivity. Vertical travel is derived from each pad's own
 * aspect ratio at motion time, so a given physical movement feels the same on
 * both axes regardless of which controller it came from. */
#define TOUCHPAD_MOUSE_BASE_SPEED 16.0f
#define TOUCHPAD_SCROLL_FINGER_SCALE 600.0f

void session_input_init(stream_input_t *input, session_t *session, app_input_t *app_input,
                        const session_config_t *config) {
    input->session = session;
    input->input = app_input;
    input->view_only = config->view_only;
    input->stick_deadzone = config->stick_deadzone;
    input->no_sdl_mouse = config->hardware_mouse;
    input->touchpad_mode = (uint8_t) config->touchpad_mode;
    input->touchpad_multitouch = config->touchpad_multitouch;
    input->touchpad_mouse_gain = TOUCHPAD_MOUSE_BASE_SPEED *
                                            (float) config->touchpad_speed;
    input->touchpad_scroll_scale = config->touchpad_natural_scroll
                                              ? TOUCHPAD_SCROLL_FINGER_SCALE
                                              : -TOUCHPAD_SCROLL_FINGER_SCALE;
    input->touchpads = NULL;
    input->touchpad_count = 0;
#if FEATURE_INPUT_EVMOUSE
    if (!config->view_only && config->hardware_mouse) {
        session_evmouse_init(&input->evmouse, session);
    }
#endif
#if TARGET_WEBOS
    // The compositor keeps some keys (e.g. the super key) whatever access policy we ask for,
    // so take physical keyboards away from it for the duration of the stream.
    input->keyboard_evdev = NULL;
    if (!config->view_only && app_configuration->syskey_capture) {
        input->keyboard_evdev = keyboard_evdev_start();
    }
#endif
}

void session_input_deinit(stream_input_t *input) {
    stream_input_touchpad_mouse_deinit(input);
#if TARGET_WEBOS
    keyboard_evdev_stop(input->keyboard_evdev);
    input->keyboard_evdev = NULL;
#endif
#if FEATURE_INPUT_EVMOUSE
    const session_config_t *config = &input->session->config;
    if (!config->view_only && config->hardware_mouse) {
        session_evmouse_deinit(&input->evmouse);
    }
#endif
}

void session_input_interrupt(stream_input_t *input) {
#if FEATURE_INPUT_EVMOUSE
    const session_config_t *config = &input->session->config;
    if (!config->view_only && config->hardware_mouse) {
        session_evmouse_interrupt(&input->evmouse);
    }
#endif
}

void session_input_started(stream_input_t *input) {
    input->started = true;
    if (!input->view_only) {
        stream_input_touchpad_mouse_init(input);
    }
    for (int i = 0, j = app_input_get_max_gamepads(input->input); i < j; ++i) {
        app_gamepad_state_t *gamepad = app_input_gamepad_state_by_index(input->input, i);
        if (gamepad == NULL) {
            continue;
        }
        stream_input_send_gamepad_arrive(input, gamepad);
    }
}

void session_input_stopped(stream_input_t *input) {
    input->started = false;
    stream_input_touchpad_mouse_deinit(input);
}

void session_input_screen_keyboard_opened(stream_input_t *input) {
#if FEATURE_INPUT_EVMOUSE
    const session_config_t *config = &input->session->config;
    if (config->hardware_mouse) {
        session_evmouse_disable(&input->evmouse);
    }
#endif
}

void session_input_screen_keyboard_closed(stream_input_t *input) {
#if FEATURE_INPUT_EVMOUSE
    const session_config_t *config = &input->session->config;
    if (config->hardware_mouse) {
        session_evmouse_enable(&input->evmouse);
    }
#endif
}

void session_input_set_mouse_grab(stream_input_t *input, bool grab) {
#if FEATURE_INPUT_EVMOUSE
    const session_config_t *config = &input->session->config;
    if (!config->view_only && config->hardware_mouse) {
        session_evmouse_set_grab(&input->evmouse, grab ? SDL_TRUE : SDL_FALSE);
    }
#else
    (void) input;
    (void) grab;
#endif
}