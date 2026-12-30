#pragma once

#include <stdbool.h>
#include <SDL_events.h>

typedef struct session_t session_t;

typedef struct app_gamepad_state_t app_gamepad_state_t;

void session_gamepad_added(session_t *session, app_gamepad_state_t *gamepad);

bool session_handle_input_event(session_t *session, const SDL_Event *event);

void session_update_touchpad_tap_hold(session_t *session);
