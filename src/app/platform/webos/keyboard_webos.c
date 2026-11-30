#include "app.h"

#include "ui/root.h"

#include "stream/input/session_input.h"
#include "stream/input/vk.h"
#include "stream/session.h"
#include "stream/session_priv.h"

#include <Limelight.h>
#include <SDL.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "keyboard_gui.h"

#include "util/bus.h"
#include "util/user_event.h"
#include "logging.h"
#include "app_webos.h"

#define TV_REMOTE_TOGGLE_SOFT_INPUT 0

bool stream_input_webos_intercept_remote_keys(stream_input_t *input, const SDL_KeyboardEvent *event, short *keyCode) {
    session_t *session = input->session;
    app_t *app = session->app;
    switch ((unsigned int) event->keysym.scancode) {
        case SDL_SCANCODE_WEBOS_EXIT: {
            if (event->state == SDL_PRESSED) {
                bus_pushevent(USER_OPEN_OVERLAY, NULL, NULL);
            }
            return true;
        }
        case SDL_SCANCODE_WEBOS_HOME: {
            if (event->state == SDL_RELEASED) {
                app_webos_open_ribbon();
            }
            return true;
        }
        case SDL_SCANCODE_WEBOS_BACK:
            *keyCode = VK_ESCAPE /* SDL_SCANCODE_ESCAPE */;
            return false;
        case SDL_SCANCODE_WEBOS_CH_UP:
            *keyCode = VK_PRIOR /* SDL_SCANCODE_PAGEUP */;
            return false;
        case SDL_SCANCODE_WEBOS_CH_DOWN:
            *keyCode = VK_NEXT /* SDL_SCANCODE_PAGEDOWN */;
            return false;
        case SDL_SCANCODE_WEBOS_YELLOW:
            if (input->view_only) {
                return true;
            }
            if (app_ui_get_input_mode(&app->ui.input) & UI_INPUT_MODE_POINTER_FLAG) {
                LiSendMouseButtonEvent(event->type == SDL_KEYDOWN ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE,
                                       BUTTON_RIGHT);
                return true;
            } else {
                *keyCode = VK_MENU;
                return false;
            }
        case SDL_SCANCODE_WEBOS_RED:
            bus_pushevent(USER_OPEN_OVERLAY, NULL, NULL);
            return true;
#if TV_REMOTE_TOGGLE_SOFT_INPUT
            case SDL_SCANCODE_WEBOS_BLUE:
                if (absinput_no_control) return true;
                if (!app_text_input_active()) {
                    app_start_text_input(0, 0, ui_display_width, ui_display_height);
                } else {
                    app_stop_text_input();
                }
                return true;
            case SDL_SCANCODE_WEBOS_GREEN:
                if (absinput_no_control) return true;
                session_toggle_vmouse(session);
                return true;
#endif
        default:
            return false;
    }
}

#define GUI_MONITOR_MAX_FDS 8

struct keyboard_gui_t {
    int fds[GUI_MONITOR_MAX_FDS];
    unsigned count;
};

static bool has_key(const unsigned char *bits, unsigned key) {
    return (bits[key / 8] & (1u << (key % 8))) != 0;
}

static bool is_gui_keyboard(int fd) {
    unsigned char keys[(KEY_MAX / 8) + 1] = {0};
    return ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 &&
           has_key(keys, KEY_A) && has_key(keys, KEY_LEFTCTRL) &&
           (has_key(keys, KEY_LEFTMETA) || has_key(keys, KEY_RIGHTMETA));
}

keyboard_gui_t *keyboard_gui_open(void) {
    keyboard_gui_t *keyboard = calloc(1, sizeof(*keyboard));
    if (keyboard == NULL) {
        return NULL;
    }
    DIR *dir = opendir("/dev/input");
    if (dir == NULL) {
        free(keyboard);
        return NULL;
    }
    struct dirent *entry;
    while (keyboard->count < GUI_MONITOR_MAX_FDS && (entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }
        char path[64];
        if (snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name) >= (int) sizeof(path)) {
            continue;
        }
        // SDL continues to receive both mouse and keyboard events.
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        if (!is_gui_keyboard(fd)) {
            close(fd);
            continue;
        }
        keyboard->fds[keyboard->count++] = fd;
    }
    closedir(dir);
    if (keyboard->count == 0) {
        free(keyboard);
        return NULL;
    }
    return keyboard;
}

int keyboard_gui_state(const keyboard_gui_t *keyboard) {
    if (keyboard == NULL) {
        return -1;
    }
    int modifiers = 0;
    for (unsigned i = 0; i < keyboard->count; i++) {
        unsigned char keys[(KEY_MAX / 8) + 1] = {0};
        if (ioctl(keyboard->fds[i], EVIOCGKEY(sizeof(keys)), keys) < 0) {
            return -1;
        }
        if (has_key(keys, KEY_LEFTMETA)) {
            modifiers |= KMOD_LGUI;
        }
        if (has_key(keys, KEY_RIGHTMETA)) {
            modifiers |= KMOD_RGUI;
        }
    }
    return modifiers;
}

void keyboard_gui_close(keyboard_gui_t *keyboard) {
    if (keyboard == NULL) {
        return;
    }
    for (unsigned i = 0; i < keyboard->count; i++) {
        close(keyboard->fds[i]);
    }
    free(keyboard);
}
