#pragma once

typedef struct keyboard_gui_t keyboard_gui_t;

keyboard_gui_t *keyboard_gui_open(void);

/** Return the physical SDL GUI modifier bits, or -1 if they cannot be read. */
int keyboard_gui_state(const keyboard_gui_t *keyboard);

void keyboard_gui_close(keyboard_gui_t *keyboard);
