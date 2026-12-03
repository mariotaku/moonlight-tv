/*
 * Exclusive keyboard grab for webOS. Based on the approach used by the aurora-tv fork
 * (src/app/platform/webos/keyboard_evdev.c), but keys are posted back to SDL instead of
 * being sent to the host directly, so everything downstream of SDL keeps working.
 */
#include "keyboard_evdev.h"

#include "logging.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/select.h>

#include <SDL.h>

#define KBD_EVDEV_MAX_FDS 8
#define KBD_EVDEV_BUSY_MS 250u
/* Stored in SDL_Keysym.unused, which SDL itself always leaves at 0. */
#define KBD_EVDEV_MARKER 0x45564b42u /* "EVKB" */

struct keyboard_evdev_t {
    int fds[KBD_EVDEV_MAX_FDS];
    int nfds;
    SDL_Thread *thread;
    SDL_atomic_t running;
    volatile Uint32 last_event_ticks;
    SDL_Keymod mods;
};

static inline bool has_bit(const unsigned char *bits, unsigned bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

static bool name_denied(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return true;
    }
    /* Magic Remote and LG built-in / virtual key devices must stay with the compositor. */
    return strstr(name, "LGE") != NULL || strstr(name, "M-RCU") != NULL ||
           strstr(name, "Builtin") != NULL || strstr(name, "gpio") != NULL;
}

static bool is_keyboard(int fd, char *name, size_t name_len) {
    memset(name, 0, name_len);
    if (ioctl(fd, EVIOCGNAME(name_len - 1), name) < 0) {
        name[0] = '\0';
    }
    if (name_denied(name)) {
        return false;
    }

    /* Only grab keyboards that are physically attached. webOS also exposes virtual key
     * devices ("CHECK INPUT", "Bluetooth-audio-source", "IoT keypad", ...) that advertise
     * every key code, have no physical path, and carry system remote buttons such as
     * Settings. Grabbing those takes the buttons away from the compositor. */
    struct input_id id;
    if (ioctl(fd, EVIOCGID, &id) < 0 || (id.bustype != BUS_USB && id.bustype != BUS_BLUETOOTH)) {
        return false;
    }
    char phys[64];
    memset(phys, 0, sizeof(phys));
    if (ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys) < 0 || phys[0] == '\0') {
        return false;
    }

    unsigned char keycaps[(KEY_MAX / 8) + 1];
    memset(keycaps, 0, sizeof(keycaps));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keycaps)), keycaps) < 0) {
        return false;
    }
    /* A real keyboard advertises letters and left ctrl. */
    if (!has_bit(keycaps, KEY_A) || !has_bit(keycaps, KEY_LEFTCTRL)) {
        return false;
    }
    /* Skip mice that also report a few keys; those belong to the evmouse path. */
    unsigned char relcaps[(REL_MAX / 8) + 1];
    memset(relcaps, 0, sizeof(relcaps));
    if (ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relcaps)), relcaps) == 0 &&
        has_bit(relcaps, REL_X) && has_bit(relcaps, REL_Y) && has_bit(keycaps, BTN_LEFT) &&
        !has_bit(keycaps, KEY_Q)) {
        return false;
    }
    return true;
}

static SDL_Scancode linux_key_to_scancode(unsigned code) {
    if (code >= KEY_1 && code <= KEY_0) {
        /* KEY_1..KEY_0 and SDL_SCANCODE_1..SDL_SCANCODE_0 are both contiguous, in the same order. */
        return (SDL_Scancode) (SDL_SCANCODE_1 + (code - KEY_1));
    }
    if (code >= KEY_F1 && code <= KEY_F10) {
        return (SDL_Scancode) (SDL_SCANCODE_F1 + (code - KEY_F1));
    }
    if (code >= KEY_F13 && code <= KEY_F24) {
        return (SDL_Scancode) (SDL_SCANCODE_F13 + (code - KEY_F13));
    }
    switch (code) {
        case KEY_A: return SDL_SCANCODE_A;
        case KEY_B: return SDL_SCANCODE_B;
        case KEY_C: return SDL_SCANCODE_C;
        case KEY_D: return SDL_SCANCODE_D;
        case KEY_E: return SDL_SCANCODE_E;
        case KEY_F: return SDL_SCANCODE_F;
        case KEY_G: return SDL_SCANCODE_G;
        case KEY_H: return SDL_SCANCODE_H;
        case KEY_I: return SDL_SCANCODE_I;
        case KEY_J: return SDL_SCANCODE_J;
        case KEY_K: return SDL_SCANCODE_K;
        case KEY_L: return SDL_SCANCODE_L;
        case KEY_M: return SDL_SCANCODE_M;
        case KEY_N: return SDL_SCANCODE_N;
        case KEY_O: return SDL_SCANCODE_O;
        case KEY_P: return SDL_SCANCODE_P;
        case KEY_Q: return SDL_SCANCODE_Q;
        case KEY_R: return SDL_SCANCODE_R;
        case KEY_S: return SDL_SCANCODE_S;
        case KEY_T: return SDL_SCANCODE_T;
        case KEY_U: return SDL_SCANCODE_U;
        case KEY_V: return SDL_SCANCODE_V;
        case KEY_W: return SDL_SCANCODE_W;
        case KEY_X: return SDL_SCANCODE_X;
        case KEY_Y: return SDL_SCANCODE_Y;
        case KEY_Z: return SDL_SCANCODE_Z;

        case KEY_ESC: return SDL_SCANCODE_ESCAPE;
        case KEY_MINUS: return SDL_SCANCODE_MINUS;
        case KEY_EQUAL: return SDL_SCANCODE_EQUALS;
        case KEY_BACKSPACE: return SDL_SCANCODE_BACKSPACE;
        case KEY_TAB: return SDL_SCANCODE_TAB;
        case KEY_LEFTBRACE: return SDL_SCANCODE_LEFTBRACKET;
        case KEY_RIGHTBRACE: return SDL_SCANCODE_RIGHTBRACKET;
        case KEY_ENTER: return SDL_SCANCODE_RETURN;
        case KEY_SEMICOLON: return SDL_SCANCODE_SEMICOLON;
        case KEY_APOSTROPHE: return SDL_SCANCODE_APOSTROPHE;
        case KEY_GRAVE: return SDL_SCANCODE_GRAVE;
        case KEY_BACKSLASH: return SDL_SCANCODE_BACKSLASH;
        case KEY_COMMA: return SDL_SCANCODE_COMMA;
        case KEY_DOT: return SDL_SCANCODE_PERIOD;
        case KEY_SLASH: return SDL_SCANCODE_SLASH;
        case KEY_SPACE: return SDL_SCANCODE_SPACE;
        case KEY_CAPSLOCK: return SDL_SCANCODE_CAPSLOCK;
        case KEY_102ND: return SDL_SCANCODE_NONUSBACKSLASH;

        case KEY_F11: return SDL_SCANCODE_F11;
        case KEY_F12: return SDL_SCANCODE_F12;

        case KEY_LEFTCTRL: return SDL_SCANCODE_LCTRL;
        case KEY_RIGHTCTRL: return SDL_SCANCODE_RCTRL;
        case KEY_LEFTSHIFT: return SDL_SCANCODE_LSHIFT;
        case KEY_RIGHTSHIFT: return SDL_SCANCODE_RSHIFT;
        case KEY_LEFTALT: return SDL_SCANCODE_LALT;
        case KEY_RIGHTALT: return SDL_SCANCODE_RALT;
        case KEY_LEFTMETA: return SDL_SCANCODE_LGUI;
        case KEY_RIGHTMETA: return SDL_SCANCODE_RGUI;
        case KEY_COMPOSE: return SDL_SCANCODE_APPLICATION;
        case KEY_MENU: return SDL_SCANCODE_MENU;

        case KEY_SYSRQ: return SDL_SCANCODE_PRINTSCREEN;
        case KEY_SCROLLLOCK: return SDL_SCANCODE_SCROLLLOCK;
        case KEY_PAUSE: return SDL_SCANCODE_PAUSE;
        case KEY_INSERT: return SDL_SCANCODE_INSERT;
        case KEY_HOME: return SDL_SCANCODE_HOME;
        case KEY_PAGEUP: return SDL_SCANCODE_PAGEUP;
        case KEY_DELETE: return SDL_SCANCODE_DELETE;
        case KEY_END: return SDL_SCANCODE_END;
        case KEY_PAGEDOWN: return SDL_SCANCODE_PAGEDOWN;
        case KEY_RIGHT: return SDL_SCANCODE_RIGHT;
        case KEY_LEFT: return SDL_SCANCODE_LEFT;
        case KEY_DOWN: return SDL_SCANCODE_DOWN;
        case KEY_UP: return SDL_SCANCODE_UP;

        case KEY_NUMLOCK: return SDL_SCANCODE_NUMLOCKCLEAR;
        case KEY_KPSLASH: return SDL_SCANCODE_KP_DIVIDE;
        case KEY_KPASTERISK: return SDL_SCANCODE_KP_MULTIPLY;
        case KEY_KPMINUS: return SDL_SCANCODE_KP_MINUS;
        case KEY_KPPLUS: return SDL_SCANCODE_KP_PLUS;
        case KEY_KPENTER: return SDL_SCANCODE_KP_ENTER;
        case KEY_KPDOT: return SDL_SCANCODE_KP_PERIOD;
        case KEY_KPCOMMA: return SDL_SCANCODE_KP_COMMA;
        case KEY_KP0: return SDL_SCANCODE_KP_0;
        case KEY_KP1: return SDL_SCANCODE_KP_1;
        case KEY_KP2: return SDL_SCANCODE_KP_2;
        case KEY_KP3: return SDL_SCANCODE_KP_3;
        case KEY_KP4: return SDL_SCANCODE_KP_4;
        case KEY_KP5: return SDL_SCANCODE_KP_5;
        case KEY_KP6: return SDL_SCANCODE_KP_6;
        case KEY_KP7: return SDL_SCANCODE_KP_7;
        case KEY_KP8: return SDL_SCANCODE_KP_8;
        case KEY_KP9: return SDL_SCANCODE_KP_9;

        case KEY_BACK: return SDL_SCANCODE_AC_BACK;
        case KEY_FORWARD: return SDL_SCANCODE_AC_FORWARD;
        case KEY_REFRESH: return SDL_SCANCODE_AC_REFRESH;
        case KEY_STOP: return SDL_SCANCODE_AC_STOP;
        case KEY_SEARCH: return SDL_SCANCODE_AC_SEARCH;
        case KEY_HOMEPAGE: return SDL_SCANCODE_AC_HOME;
        case KEY_BOOKMARKS: return SDL_SCANCODE_AC_BOOKMARKS;
        case KEY_MUTE: return SDL_SCANCODE_MUTE;
        case KEY_VOLUMEDOWN: return SDL_SCANCODE_VOLUMEDOWN;
        case KEY_VOLUMEUP: return SDL_SCANCODE_VOLUMEUP;
        case KEY_PLAYPAUSE: return SDL_SCANCODE_AUDIOPLAY;
        case KEY_STOPCD: return SDL_SCANCODE_AUDIOSTOP;
        case KEY_PREVIOUSSONG: return SDL_SCANCODE_AUDIOPREV;
        case KEY_NEXTSONG: return SDL_SCANCODE_AUDIONEXT;
        default: return SDL_SCANCODE_UNKNOWN;
    }
}

static SDL_Keymod scancode_to_mod(SDL_Scancode scancode) {
    switch (scancode) {
        case SDL_SCANCODE_LCTRL: return KMOD_LCTRL;
        case SDL_SCANCODE_RCTRL: return KMOD_RCTRL;
        case SDL_SCANCODE_LSHIFT: return KMOD_LSHIFT;
        case SDL_SCANCODE_RSHIFT: return KMOD_RSHIFT;
        case SDL_SCANCODE_LALT: return KMOD_LALT;
        case SDL_SCANCODE_RALT: return KMOD_RALT;
        case SDL_SCANCODE_LGUI: return KMOD_LGUI;
        case SDL_SCANCODE_RGUI: return KMOD_RGUI;
        default: return KMOD_NONE;
    }
}

static void handle_key_event(keyboard_evdev_t *kbd, const struct input_event *ev) {
    if (ev->type != EV_KEY || ev->value == 2) {
        /* value 2 is kernel autorepeat; the stream ignores repeats and the UI makes its own. */
        return;
    }
    SDL_Scancode scancode = linux_key_to_scancode(ev->code);
    if (scancode == SDL_SCANCODE_UNKNOWN) {
        return;
    }
    bool down = ev->value != 0;
    SDL_Keymod mod = scancode_to_mod(scancode);
    if (mod != KMOD_NONE) {
        /* Like SDL, the modifier state of a modifier key event already includes that key. */
        kbd->mods = (SDL_Keymod) (down ? (kbd->mods | mod) : (kbd->mods & ~mod));
    }
    kbd->last_event_ticks = SDL_GetTicks();

    SDL_Event event;
    SDL_zero(event);
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.repeat = 0;
    event.key.keysym.scancode = scancode;
    event.key.keysym.sym = SDL_GetKeyFromScancode(scancode);
    event.key.keysym.mod = kbd->mods;
    event.key.keysym.unused = KBD_EVDEV_MARKER;
    if (SDL_PushEvent(&event) < 0) {
        commons_log_warn("Input", "Keyboard evdev: failed to post key event: %s", SDL_GetError());
    }
}

static int keyboard_evdev_thread(void *arg) {
    keyboard_evdev_t *kbd = arg;
    while (SDL_AtomicGet(&kbd->running)) {
        fd_set set;
        FD_ZERO(&set);
        int maxfd = -1;
        for (int i = 0; i < kbd->nfds; i++) {
            if (kbd->fds[i] < 0) {
                continue;
            }
            FD_SET(kbd->fds[i], &set);
            if (kbd->fds[i] > maxfd) {
                maxfd = kbd->fds[i];
            }
        }
        if (maxfd < 0) {
            break;
        }
        struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};
        if (select(maxfd + 1, &set, NULL, NULL, &tv) <= 0) {
            continue;
        }
        for (int i = 0; i < kbd->nfds; i++) {
            if (kbd->fds[i] < 0 || !FD_ISSET(kbd->fds[i], &set)) {
                continue;
            }
            struct input_event evs[16];
            ssize_t n = read(kbd->fds[i], evs, sizeof(evs));
            if (n < 0) {
                if (errno == ENODEV) {
                    /* Keyboard unplugged. */
                    commons_log_info("Input", "Keyboard evdev: device removed");
                    close(kbd->fds[i]);
                    kbd->fds[i] = -1;
                }
                continue;
            }
            for (size_t j = 0, count = (size_t) n / sizeof(struct input_event); j < count; j++) {
                handle_key_event(kbd, &evs[j]);
            }
        }
    }
    return 0;
}

static int open_keyboards(keyboard_evdev_t *kbd) {
    DIR *dir = opendir("/dev/input");
    if (dir == NULL) {
        commons_log_warn("Input", "Keyboard evdev: cannot open /dev/input: %s", strerror(errno));
        return 0;
    }
    int n = 0;
    struct dirent *ent;
    while (n < KBD_EVDEV_MAX_FDS && (ent = readdir(dir)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) {
            continue;
        }
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        char name[256];
        if (!is_keyboard(fd, name, sizeof(name))) {
            close(fd);
            continue;
        }
        if (ioctl(fd, EVIOCGRAB, 1) < 0) {
            commons_log_warn("Input", "Keyboard evdev: EVIOCGRAB failed on %s (%s): %s", path, name,
                             strerror(errno));
            close(fd);
            continue;
        }
        kbd->fds[n++] = fd;
        commons_log_info("Input", "Keyboard evdev: grabbed %s (%s)", path, name);
    }
    closedir(dir);
    return n;
}

keyboard_evdev_t *keyboard_evdev_start(void) {
    keyboard_evdev_t *kbd = calloc(1, sizeof(*kbd));
    if (kbd == NULL) {
        return NULL;
    }
    for (int i = 0; i < KBD_EVDEV_MAX_FDS; i++) {
        kbd->fds[i] = -1;
    }
    kbd->nfds = open_keyboards(kbd);
    if (kbd->nfds <= 0) {
        commons_log_info("Input", "Keyboard evdev: no keyboard to grab");
        free(kbd);
        return NULL;
    }
    SDL_AtomicSet(&kbd->running, 1);
    kbd->thread = SDL_CreateThread(keyboard_evdev_thread, "kbd_evdev", kbd);
    if (kbd->thread == NULL) {
        commons_log_error("Input", "Keyboard evdev: failed to create thread: %s", SDL_GetError());
        keyboard_evdev_stop(kbd);
        return NULL;
    }
    return kbd;
}

void keyboard_evdev_stop(keyboard_evdev_t *kbd) {
    if (kbd == NULL) {
        return;
    }
    SDL_AtomicSet(&kbd->running, 0);
    if (kbd->thread != NULL) {
        SDL_WaitThread(kbd->thread, NULL);
        kbd->thread = NULL;
    }
    for (int i = 0; i < kbd->nfds; i++) {
        if (kbd->fds[i] >= 0) {
            ioctl(kbd->fds[i], EVIOCGRAB, 0);
            close(kbd->fds[i]);
            kbd->fds[i] = -1;
        }
    }
    commons_log_info("Input", "Keyboard evdev: released");
    free(kbd);
}

bool keyboard_evdev_busy(const keyboard_evdev_t *kbd) {
    if (kbd == NULL || kbd->last_event_ticks == 0) {
        return false;
    }
    return (SDL_GetTicks() - kbd->last_event_ticks) < KBD_EVDEV_BUSY_MS;
}

bool keyboard_evdev_is_injected(const SDL_KeyboardEvent *event) {
    return event->keysym.unused == KBD_EVDEV_MARKER;
}
