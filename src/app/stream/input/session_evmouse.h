#pragma once

#include <stdbool.h>
#include <SDL_events.h>
#include <SDL_thread.h>

typedef struct session_t session_t;

typedef struct session_evmouse_reader_t session_evmouse_reader_t;

/**
 * "Use mouse hardware": USB/Bluetooth mice are read from their evdev nodes and grabbed
 * (EVIOCGRAB) while the stream is in front, so their movement goes to the host as relative
 * motion and the TV never sees it. The Magic Remote and the TV's own input devices are never
 * taken, and mice connected during the stream are picked up.
 *
 * The TV keeps drawing its own large pointer where it was last left, so that pointer is
 * hidden while a grabbed mouse is in use, and shown again when the Magic Remote is used.
 */
typedef struct session_evmouse_t {
    session_t *session;
    session_evmouse_reader_t *reader;
    /* TV pointer state, main thread only. */
    struct {
        bool hidden;
        Uint32 hidden_at;
        bool anchored;
        int anchor_x, anchor_y;
        /* Where SDL last reported the remote's pointer. */
        bool remote_seen;
        int remote_x, remote_y;
    } tv_pointer;
} session_evmouse_t;

void session_evmouse_init(session_evmouse_t *mouse, session_t *session);

/** Runs from the SDL event filter (session teardown): does not wait for the reader thread. */
void session_evmouse_deinit(session_evmouse_t *mouse);

void session_evmouse_interrupt(session_evmouse_t *mouse);

void session_evmouse_disable(session_evmouse_t *mouse);

void session_evmouse_enable(session_evmouse_t *mouse);

/** Take mice while the stream is in front, hand them back to the TV otherwise. Main thread. */
void session_evmouse_set_grab(session_evmouse_t *mouse, SDL_bool grab);

/** Pointer motion from SDL, i.e. from the Magic Remote (grabbed mice never reach SDL). Main thread. */
void session_evmouse_remote_moved(session_evmouse_t *mouse, const SDL_MouseMotionEvent *event);

/** A button press from SDL, i.e. from the Magic Remote. Main thread. */
void session_evmouse_remote_button(session_evmouse_t *mouse);
