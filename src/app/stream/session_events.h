#pragma once

#include <stdbool.h>
#include <SDL_events.h>

#include "config.h"

typedef struct session_t session_t;

bool session_handle_input_event(session_t *session, const SDL_Event *event);

void session_update_touchpad_tap_hold(session_t *session);

#if TARGET_WEBOS
void session_update_webos_gui(session_t *session);
#endif
