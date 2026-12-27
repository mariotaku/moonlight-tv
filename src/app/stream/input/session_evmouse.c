/*
 * "Use mouse hardware" on webOS: grab USB/Bluetooth mice through evdev while the stream is
 * in front, send their input to the host, and keep the TV's own pointer out of the way.
 *
 * The reader thread owns the devices. While the grab is wanted it looks at /dev/input every
 * couple of seconds, so mice connected during the stream (or Bluetooth mice that went to sleep
 * and came back under a new event node) are taken too, and devices that go away are dropped.
 * Nothing waits for a mouse to exist: without one, the stream simply runs without it.
 */
#include "session_evmouse.h"

#include "app.h"
#include "stream/session_priv.h"
#include "util/bus.h"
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
#include <sys/stat.h>

#include <SDL.h>

#define EVMOUSE_MAX_DEVS 8
#define EVMOUSE_MAX_NODES 64
#define EVMOUSE_RESCAN_MS 2000u
/* A mouse found with a button held down is taken once the buttons are up; look again soon,
 * but not forever. */
#define EVMOUSE_RETRY_MS 100u
#define EVMOUSE_DEFER_MAX_MS 3000u
/* TV pointer: motion reported this soon after hiding is the TV settling, not the remote. */
#define TV_POINTER_SETTLE_MS 400u
/* Magic Remote movement, in window pixels, that counts as using the remote. */
#define TV_POINTER_SHOW_DISTANCE 24

/* While the TV pointer is hidden and the mouse in use, the remote's resting place is noted
 * this often, so slow drift of a remote lying still never adds up to a movement. */
#define TV_POINTER_REANCHOR_MS 1000u

#define EVMOUSE_BTN_FIRST BTN_LEFT
#define EVMOUSE_BTN_LAST BTN_TASK

typedef struct node_id_t {
    dev_t rdev;
    ino_t ino;
} node_id_t;

typedef struct mouse_dev_t {
    int fd;
    node_id_t node;
    char path[64];
    char name[64];
    /* Buttons pressed and not released yet (bit n: EVMOUSE_BTN_FIRST + n). */
    Uint32 held;
    /* Motion since the last SYN_REPORT. */
    int dx, dy;
    /* Events were lost (SYN_DROPPED): ignore the rest of the report, then read the buttons. */
    bool dropped;
} mouse_dev_t;

struct session_evmouse_reader_t {
    /* Owned by the reader thread. */
    mouse_dev_t devs[EVMOUSE_MAX_DEVS];
    int ndevs;
    node_id_t rejected[EVMOUSE_MAX_NODES];
    int nrejected;
    node_id_t failed[EVMOUSE_MAX_NODES];
    int nfailed;
    bool active_applied;
    bool retry_soon;
    Uint32 defer_since;
    Uint32 last_scan_ticks;
    Uint32 last_anchor_post;

    /* Shared. */
    app_t *app;
    session_t *session;
    /* Held while input is handed to the session; `running` is cleared under it. */
    SDL_mutex *lock;
    SDL_Thread *thread;
    SDL_atomic_t refs;
    SDL_atomic_t running;
    SDL_atomic_t active;
    SDL_atomic_t disabled;
    /* The stream is ending: mice are not taken again. */
    SDL_atomic_t interrupted;
    /* SDL buttons (bit n: button n) pressed on the host and not released yet; under `lock`. */
    Uint32 host_held;
    SDL_atomic_t anchor_pending;
    /* Set when a TV pointer hide has been asked of the main thread, cleared when it shows it. */
    SDL_atomic_t hide_requested;
    int wake[2];
};

static inline bool has_bit(const unsigned char *bits, unsigned bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

/* --- Telling mice from the TV's own devices --- */

/* Whole words only: "Apple Magic Mouse" is a mouse, "LGE m-RCU" and "IoT keypad" are the TV's.
 * On an LG C3 the remote's keys also arrive through "IoT keypad", and the Bluetooth stack has a
 * "Bluetooth-audio-source" device. */
static bool name_is_tv_device(const char *name) {
    static const char *const words[] = {"lge", "rcu", "mrcu", "remote", "iot", "lot", "keypad", "audio",
                                        "virtual", "uinput"};
    const char *p = name;
    while (*p != '\0') {
        while (*p != '\0' && !SDL_isalnum((unsigned char) *p)) {
            p++;
        }
        const char *start = p;
        while (*p != '\0' && SDL_isalnum((unsigned char) *p)) {
            p++;
        }
        size_t len = (size_t) (p - start);
        for (size_t w = 0; len > 0 && w < SDL_arraysize(words); w++) {
            if (strlen(words[w]) == len && SDL_strncasecmp(start, words[w], len) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* A mouse: relative X/Y and a left button, on a USB or Bluetooth bus, and not one of the TV's
 * own devices by name (the Magic Remote's pointer must stay with the TV). */
static bool is_mouse(int fd, char *name, size_t name_len) {
    memset(name, 0, name_len);
    if (ioctl(fd, EVIOCGNAME(name_len - 1), name) < 0) {
        name[0] = '\0';
    }
    struct input_id id;
    if (ioctl(fd, EVIOCGID, &id) < 0 || (id.bustype != BUS_USB && id.bustype != BUS_BLUETOOTH)) {
        return false;
    }
    if (name_is_tv_device(name)) {
        return false;
    }
    unsigned char keycaps[(KEY_MAX / 8) + 1];
    unsigned char relcaps[(REL_MAX / 8) + 1];
    memset(keycaps, 0, sizeof(keycaps));
    memset(relcaps, 0, sizeof(relcaps));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keycaps)), keycaps) < 0 ||
        ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relcaps)), relcaps) < 0) {
        return false;
    }
    return has_bit(relcaps, REL_X) && has_bit(relcaps, REL_Y) && has_bit(keycaps, BTN_LEFT);
}

/* Buttons down right now, as `mouse_dev_t.held` bits; false when they cannot be read. */
static bool buttons_down(int fd, Uint32 *held) {
    unsigned char keys[(KEY_MAX / 8) + 1];
    memset(keys, 0, sizeof(keys));
    *held = 0;
    if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0) {
        return false;
    }
    for (unsigned code = EVMOUSE_BTN_FIRST; code <= EVMOUSE_BTN_LAST; code++) {
        if (has_bit(keys, code)) {
            *held |= 1u << (code - EVMOUSE_BTN_FIRST);
        }
    }
    return true;
}

static bool any_button_down(int fd) {
    Uint32 held;
    return buttons_down(fd, &held) && held != 0;
}

static bool node_equal(node_id_t a, node_id_t b) {
    return a.rdev == b.rdev && a.ino == b.ino;
}

static bool node_in(const node_id_t *list, int count, node_id_t node) {
    for (int i = 0; i < count; i++) {
        if (node_equal(list[i], node)) {
            return true;
        }
    }
    return false;
}

static void node_add(node_id_t *list, int *count, node_id_t node) {
    if (*count < EVMOUSE_MAX_NODES && !node_in(list, *count, node)) {
        list[(*count)++] = node;
    }
}

static void node_prune(node_id_t *list, int *count, const node_id_t *present, int npresent) {
    int kept = 0;
    for (int i = 0; i < *count; i++) {
        if (node_in(present, npresent, list[i])) {
            list[kept++] = list[i];
        }
    }
    *count = kept;
}

/* --- Handing input to the session --- */

static Uint8 sdl_button(unsigned code) {
    switch (code) {
        case BTN_LEFT:
            return SDL_BUTTON_LEFT;
        case BTN_RIGHT:
            return SDL_BUTTON_RIGHT;
        case BTN_MIDDLE:
            return SDL_BUTTON_MIDDLE;
        case BTN_SIDE:
            return SDL_BUTTON_X1;
        case BTN_EXTRA:
            return SDL_BUTTON_X2;
        default:
            return 0;
    }
}

static void tv_pointer_hide_action(void *data);
static void tv_pointer_reanchor_action(void *data);

/* The grabbed mouse was used: have the main thread hide the TV's pointer (once), and while it
 * stays hidden, note where the remote rests now and then. */
static void request_tv_pointer_hide(session_evmouse_reader_t *reader) {
    Uint32 now = SDL_GetTicks();
    if (SDL_AtomicCAS(&reader->hide_requested, 0, 1)) {
        reader->last_anchor_post = now;
        app_bus_post(reader->app, tv_pointer_hide_action, reader->app);
    } else if (SDL_TICKS_PASSED(now, reader->last_anchor_post + TV_POINTER_REANCHOR_MS) &&
               SDL_AtomicCAS(&reader->anchor_pending, 0, 1)) {
        reader->last_anchor_post = now;
        app_bus_post(reader->app, tv_pointer_reanchor_action, reader->app);
    }
}

/* Under `lock`, with the stream started: release every button the host still has down. */
static void release_host_buttons_locked(session_evmouse_reader_t *reader) {
    session_t *session = reader->session;
    for (Uint8 button = 1; reader->host_held != 0 && button < 32; button++) {
        if (reader->host_held & (1u << button)) {
            SDL_MouseButtonEvent up;
            SDL_zero(up);
            up.type = SDL_MOUSEBUTTONUP;
            up.state = SDL_RELEASED;
            up.button = button;
            stream_input_handle_mbutton(&session->input, &up);
            reader->host_held &= ~(1u << button);
        }
    }
}

/* Hand one event to the session, unless it is going away, input is blocked (overlay), or the
 * screen keyboard is open. Releases are let through whenever the stream runs, so the host is
 * never left with a button held down. Returns whether the event was used. */
static bool dispatch(session_evmouse_reader_t *reader, const SDL_Event *event, bool release) {
    bool used = false;
    SDL_LockMutex(reader->lock);
    if (SDL_AtomicGet(&reader->running)) {
        session_t *session = reader->session;
        bool accepting = session_accepting_input(session) && !SDL_AtomicGet(&reader->disabled);
        if (accepting || (release && session->input.started)) {
            Uint32 bit = event->button.button < 32 ? 1u << event->button.button : 0;
            switch (event->type) {
                case SDL_MOUSEBUTTONDOWN:
                    stream_input_handle_mbutton(&session->input, &event->button);
                    reader->host_held |= bit;
                    break;
                case SDL_MOUSEBUTTONUP:
                    /* Not when the host never got the press, or was already given the release
                     * (see session_evmouse_set_grab). */
                    if (reader->host_held & bit) {
                        stream_input_handle_mbutton(&session->input, &event->button);
                        reader->host_held &= ~bit;
                    }
                    break;
                case SDL_MOUSEMOTION:
                    stream_input_handle_mmotion(&session->input, &event->motion, true);
                    break;
                case SDL_MOUSEWHEEL:
                    stream_input_handle_mwheel(&session->input, &event->wheel);
                    break;
                default:
                    break;
            }
            used = accepting;
        }
        if (!session->input.started) {
            reader->host_held = 0;
        }
    }
    SDL_UnlockMutex(reader->lock);
    return used;
}

static void send_button(session_evmouse_reader_t *reader, unsigned code, bool down) {
    Uint8 button = sdl_button(code);
    if (button == 0) {
        return;
    }
    SDL_Event event;
    SDL_zero(event);
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.button = button;
    if (dispatch(reader, &event, !down) && down) {
        request_tv_pointer_hide(reader);
    }
}

static void flush_motion(session_evmouse_reader_t *reader, mouse_dev_t *dev) {
    if (dev->dx == 0 && dev->dy == 0) {
        return;
    }
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_MOUSEMOTION;
    event.motion.xrel = dev->dx;
    event.motion.yrel = dev->dy;
    dev->dx = dev->dy = 0;
    if (dispatch(reader, &event, false)) {
        request_tv_pointer_hide(reader);
    }
}

/* After lost events: the buttons as the device has them now, told to the host as changes. */
static void resync_buttons(session_evmouse_reader_t *reader, mouse_dev_t *dev) {
    Uint32 now;
    if (!buttons_down(dev->fd, &now)) {
        now = 0;
    }
    for (unsigned code = EVMOUSE_BTN_FIRST; code <= EVMOUSE_BTN_LAST; code++) {
        Uint32 bit = 1u << (code - EVMOUSE_BTN_FIRST);
        if ((dev->held ^ now) & bit) {
            dev->held ^= bit;
            send_button(reader, code, (now & bit) != 0);
        }
    }
}

static void handle_event(session_evmouse_reader_t *reader, mouse_dev_t *dev, const struct input_event *ev) {
    if (dev->dropped) {
        if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
            dev->dropped = false;
            resync_buttons(reader, dev);
        }
        return;
    }
    switch (ev->type) {
        case EV_REL:
            switch (ev->code) {
                case REL_X:
                    dev->dx += ev->value;
                    break;
                case REL_Y:
                    dev->dy += ev->value;
                    break;
                case REL_WHEEL:
                case REL_HWHEEL: {
                    flush_motion(reader, dev);
                    SDL_Event event;
                    SDL_zero(event);
                    event.type = SDL_MOUSEWHEEL;
                    if (ev->code == REL_WHEEL) {
                        event.wheel.y = ev->value;
                    } else {
                        event.wheel.x = ev->value;
                    }
                    if (dispatch(reader, &event, false)) {
                        request_tv_pointer_hide(reader);
                    }
                    break;
                }
                default:
                    break;
            }
            break;
        case EV_KEY:
            if (ev->code >= EVMOUSE_BTN_FIRST && ev->code <= EVMOUSE_BTN_LAST && ev->value != 2) {
                flush_motion(reader, dev);
                Uint32 bit = 1u << (ev->code - EVMOUSE_BTN_FIRST);
                if (ev->value) {
                    dev->held |= bit;
                } else {
                    dev->held &= ~bit;
                }
                send_button(reader, ev->code, ev->value != 0);
            }
            break;
        case EV_SYN:
            if (ev->code == SYN_REPORT) {
                flush_motion(reader, dev);
            } else if (ev->code == SYN_DROPPED) {
                dev->dx = dev->dy = 0;
                dev->dropped = true;
            }
            break;
        default:
            break;
    }
}

/* --- Devices --- */

static void release_dev(session_evmouse_reader_t *reader, int index, const char *reason) {
    mouse_dev_t *dev = &reader->devs[index];
    /* Buttons still held would stay pressed on the host: a grabbed button's release is only
     * ever seen here. */
    for (unsigned code = EVMOUSE_BTN_FIRST; code <= EVMOUSE_BTN_LAST; code++) {
        if (dev->held & (1u << (code - EVMOUSE_BTN_FIRST))) {
            send_button(reader, code, false);
        }
    }
    ioctl(dev->fd, EVIOCGRAB, 0);
    close(dev->fd);
    commons_log_info("EvMouse", "Released %s (%s): %s", dev->path, dev->name, reason);
    reader->ndevs--;
    if (index != reader->ndevs) {
        reader->devs[index] = reader->devs[reader->ndevs];
    }
}

static void release_all(session_evmouse_reader_t *reader, const char *reason) {
    while (reader->ndevs > 0) {
        release_dev(reader, reader->ndevs - 1, reason);
    }
}

/* Put off grabbing while a button is down: the press went to the TV, and grabbing would hide
 * its release from it. Returns true when the grab should wait. */
static bool defer_for_held_button(session_evmouse_reader_t *reader, const char *path, const char *name) {
    Uint32 now = SDL_GetTicks();
    if (reader->defer_since == 0) {
        reader->defer_since = now != 0 ? now : 1;
        commons_log_info("EvMouse", "%s (%s) has a button down, waiting for it to be released", path, name);
    }
    if (SDL_TICKS_PASSED(now, reader->defer_since + EVMOUSE_DEFER_MAX_MS)) {
        commons_log_warn("EvMouse", "%s (%s) still reports a button down, grabbing anyway", path, name);
        return false;
    }
    reader->retry_soon = true;
    return true;
}

static void scan_mice(session_evmouse_reader_t *reader) {
    reader->retry_soon = false;
    DIR *dir = opendir("/dev/input");
    if (dir == NULL) {
        commons_log_warn("EvMouse", "Cannot open /dev/input: %s", strerror(errno));
        return;
    }
    node_id_t present[EVMOUSE_MAX_NODES];
    int npresent = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) {
            continue;
        }
        char path[64];
        if ((size_t) snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name) >= sizeof(path)) {
            continue;
        }
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISCHR(st.st_mode)) {
            continue;
        }
        node_id_t node = {.rdev = st.st_rdev, .ino = st.st_ino};
        if (npresent < EVMOUSE_MAX_NODES) {
            present[npresent++] = node;
        }
        bool taken = false;
        for (int i = 0; i < reader->ndevs; i++) {
            taken = taken || node_equal(reader->devs[i].node, node);
        }
        if (taken || node_in(reader->rejected, reader->nrejected, node) || reader->ndevs >= EVMOUSE_MAX_DEVS) {
            continue;
        }
        bool warned = node_in(reader->failed, reader->nfailed, node);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            /* Usually a node that is not ours to read; a new node may also be root-only until
             * udev has applied its permissions, so keep trying. */
            if (!warned && errno != ENXIO) {
                commons_log_debug("EvMouse", "Cannot open %s: %s", path, strerror(errno));
            }
            node_add(reader->failed, &reader->nfailed, node);
            continue;
        }
        char name[256];
        if (!is_mouse(fd, name, sizeof(name))) {
            close(fd);
            node_add(reader->rejected, &reader->nrejected, node);
            continue;
        }
        bool held = any_button_down(fd);
        if (held && defer_for_held_button(reader, path, name)) {
            close(fd);
            continue;
        }
        if (ioctl(fd, EVIOCGRAB, 1) != 0) {
            if (!warned) {
                commons_log_warn("EvMouse", "Cannot grab %s (%s): %s", path, name, strerror(errno));
            }
            close(fd);
            node_add(reader->failed, &reader->nfailed, node);
            continue;
        }
        /* A button pressed between the check above and the grab. */
        if (!held && any_button_down(fd) && defer_for_held_button(reader, path, name)) {
            ioctl(fd, EVIOCGRAB, 0);
            close(fd);
            continue;
        }
        mouse_dev_t *dev = &reader->devs[reader->ndevs++];
        SDL_zerop(dev);
        dev->fd = fd;
        dev->node = node;
        SDL_strlcpy(dev->path, path, sizeof(dev->path));
        SDL_strlcpy(dev->name, name, sizeof(dev->name));
        commons_log_info("EvMouse", "Grabbed %s (%s)", path, name);
    }
    closedir(dir);
    if (!reader->retry_soon) {
        reader->defer_since = 0;
    }
    node_prune(reader->rejected, &reader->nrejected, present, npresent);
    node_prune(reader->failed, &reader->nfailed, present, npresent);
}

/* Returns false when the device should be dropped (unplugged, switched off, failing). */
static bool read_dev(session_evmouse_reader_t *reader, mouse_dev_t *dev) {
    for (;;) {
        struct input_event evs[32];
        ssize_t n = read(dev->fd, evs, sizeof(evs));
        if (n > 0) {
            for (size_t i = 0, count = (size_t) n / sizeof(struct input_event); i < count; i++) {
                handle_event(reader, dev, &evs[i]);
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
    }
}

/* --- Reader thread --- */

static void poke(session_evmouse_reader_t *reader) {
    char c = 1;
    if (write(reader->wake[1], &c, 1) < 0 && errno != EAGAIN) {
        commons_log_warn("EvMouse", "Cannot wake reader: %s", strerror(errno));
    }
}

static void reader_unref(session_evmouse_reader_t *reader) {
    if (SDL_AtomicDecRef(&reader->refs)) {
        close(reader->wake[0]);
        close(reader->wake[1]);
        SDL_DestroyMutex(reader->lock);
        free(reader);
    }
}

static int reader_thread(void *arg) {
    session_evmouse_reader_t *reader = arg;
    while (SDL_AtomicGet(&reader->running)) {
        bool active = SDL_AtomicGet(&reader->active) != 0;
        if (active != reader->active_applied) {
            reader->active_applied = active;
            if (active) {
                reader->nrejected = 0;
                reader->nfailed = 0;
                reader->defer_since = 0;
                reader->last_scan_ticks = 0;
            } else {
                release_all(reader, "stream not in front");
            }
        }
        Uint32 interval = reader->retry_soon ? EVMOUSE_RETRY_MS : EVMOUSE_RESCAN_MS;
        if (active && (reader->last_scan_ticks == 0 ||
                       SDL_TICKS_PASSED(SDL_GetTicks(), reader->last_scan_ticks + interval))) {
            scan_mice(reader);
            reader->last_scan_ticks = SDL_GetTicks() != 0 ? SDL_GetTicks() : 1;
            interval = reader->retry_soon ? EVMOUSE_RETRY_MS : EVMOUSE_RESCAN_MS;
        }

        fd_set set;
        FD_ZERO(&set);
        FD_SET(reader->wake[0], &set);
        int maxfd = reader->wake[0];
        for (int i = 0; i < reader->ndevs; i++) {
            FD_SET(reader->devs[i].fd, &set);
            if (reader->devs[i].fd > maxfd) {
                maxfd = reader->devs[i].fd;
            }
        }
        Uint32 wait_ms = 1000;
        if (active) {
            Uint32 elapsed = SDL_GetTicks() - reader->last_scan_ticks;
            wait_ms = elapsed >= interval ? 0 : interval - elapsed;
        }
        struct timeval tv = {.tv_sec = (long) (wait_ms / 1000), .tv_usec = (long) (wait_ms % 1000) * 1000};
        if (select(maxfd + 1, &set, NULL, NULL, &tv) <= 0 || !SDL_AtomicGet(&reader->running)) {
            continue;
        }
        if (FD_ISSET(reader->wake[0], &set)) {
            char buf[16];
            while (read(reader->wake[0], buf, sizeof(buf)) > 0) {
            }
        }
        for (int i = reader->ndevs - 1; i >= 0; i--) {
            if (FD_ISSET(reader->devs[i].fd, &set) && !read_dev(reader, &reader->devs[i])) {
                release_dev(reader, i, "device gone");
            }
        }
    }
    /* The session is gone: nothing is handed to it any more (see dispatch), only the devices
     * are given back. */
    release_all(reader, "stopped");
    reader_unref(reader);
    return 0;
}

static session_evmouse_reader_t *reader_start(app_t *app, session_t *session) {
    session_evmouse_reader_t *reader = calloc(1, sizeof(*reader));
    if (reader == NULL) {
        return NULL;
    }
    if (pipe(reader->wake) != 0) {
        commons_log_error("EvMouse", "Cannot create wake pipe: %s", strerror(errno));
        free(reader);
        return NULL;
    }
    for (int i = 0; i < 2; i++) {
        fcntl(reader->wake[i], F_SETFL, fcntl(reader->wake[i], F_GETFL) | O_NONBLOCK);
        fcntl(reader->wake[i], F_SETFD, FD_CLOEXEC);
    }
    reader->app = app;
    reader->session = session;
    reader->lock = SDL_CreateMutex();
    SDL_AtomicSet(&reader->refs, 2);
    SDL_AtomicSet(&reader->running, 1);
    reader->thread = SDL_CreateThread(reader_thread, "evmouse", reader);
    if (reader->thread == NULL) {
        commons_log_error("EvMouse", "Cannot start reader: %s", SDL_GetError());
        close(reader->wake[0]);
        close(reader->wake[1]);
        SDL_DestroyMutex(reader->lock);
        free(reader);
        return NULL;
    }
    return reader;
}

/* --- TV pointer (main thread) --- */

static void tv_pointer_set(bool visible) {
#if TARGET_WEBOS
    if (!SDL_webOSCursorVisibility(visible ? SDL_TRUE : SDL_FALSE)) {
        commons_log_warn("EvMouse", "Could not %s the TV pointer", visible ? "show" : "hide");
        return;
    }
    commons_log_info("EvMouse", "TV pointer %s", visible ? "shown" : "hidden");
#else
    (void) visible;
#endif
}

static void tv_pointer_show(session_evmouse_t *mouse, const char *why) {
    if (!mouse->tv_pointer.hidden) {
        return;
    }
    mouse->tv_pointer.hidden = false;
    mouse->tv_pointer.anchored = false;
    if (mouse->reader != NULL) {
        SDL_AtomicSet(&mouse->reader->hide_requested, 0);
    }
    commons_log_info("EvMouse", "Showing the TV pointer: %s", why);
    tv_pointer_set(true);
}

static void tv_pointer_hide_action(void *data) {
    app_t *app = data;
    session_t *session = app->session;
    if (session == NULL || session->input.evmouse.reader == NULL) {
        return;
    }
    session_evmouse_t *mouse = &session->input.evmouse;
    /* The grab may have ended (overlay opened) while this was on its way. */
    if (!SDL_AtomicGet(&mouse->reader->active)) {
        SDL_AtomicSet(&mouse->reader->hide_requested, 0);
        return;
    }
    if (mouse->tv_pointer.hidden) {
        return;
    }
    mouse->tv_pointer.hidden = true;
    mouse->tv_pointer.hidden_at = SDL_GetTicks();
    mouse->tv_pointer.anchored = false;
    tv_pointer_set(false);
}

/* The mouse is still in use with the TV pointer hidden: distance counts from where the remote
 * is now. */
static void tv_pointer_reanchor_action(void *data) {
    app_t *app = data;
    session_t *session = app->session;
    if (session == NULL || session->input.evmouse.reader == NULL) {
        return;
    }
    session_evmouse_t *mouse = &session->input.evmouse;
    SDL_AtomicSet(&mouse->reader->anchor_pending, 0);
    if (mouse->tv_pointer.hidden && mouse->tv_pointer.anchored && mouse->tv_pointer.remote_seen) {
        mouse->tv_pointer.anchor_x = mouse->tv_pointer.remote_x;
        mouse->tv_pointer.anchor_y = mouse->tv_pointer.remote_y;
    }
}

void session_evmouse_remote_moved(session_evmouse_t *mouse, const SDL_MouseMotionEvent *event) {
    mouse->tv_pointer.remote_seen = true;
    mouse->tv_pointer.remote_x = event->x;
    mouse->tv_pointer.remote_y = event->y;
    if (!mouse->tv_pointer.hidden) {
        return;
    }
    /* SDL also reports motion when the pointer enters the window, which the TV may do around
     * hiding it, and a remote lying still can report small movements: only a real movement of
     * the remote brings the pointer back. */
    if (!SDL_TICKS_PASSED(SDL_GetTicks(), mouse->tv_pointer.hidden_at + TV_POINTER_SETTLE_MS) ||
        !mouse->tv_pointer.anchored) {
        mouse->tv_pointer.anchored = true;
        mouse->tv_pointer.anchor_x = event->x;
        mouse->tv_pointer.anchor_y = event->y;
        return;
    }
    long dx = event->x - mouse->tv_pointer.anchor_x;
    long dy = event->y - mouse->tv_pointer.anchor_y;
    if (dx * dx + dy * dy > (long) TV_POINTER_SHOW_DISTANCE * TV_POINTER_SHOW_DISTANCE) {
        tv_pointer_show(mouse, "the Magic Remote moved");
    }
}

void session_evmouse_remote_button(session_evmouse_t *mouse) {
    tv_pointer_show(mouse, "the Magic Remote was clicked");
}

/* --- Session API --- */

void session_evmouse_init(session_evmouse_t *mouse, session_t *session) {
    SDL_zerop(mouse);
    mouse->session = session;
    mouse->reader = reader_start(session->app, session);
}

void session_evmouse_deinit(session_evmouse_t *mouse) {
    tv_pointer_show(mouse, "stream ended");
    session_evmouse_reader_t *reader = mouse->reader;
    if (reader == NULL) {
        return;
    }
    mouse->reader = NULL;
    /* This runs inside SDL_FilterEvents with SDL's event queue locked, so the reader (which
     * may be posting to the bus) is not waited for. After `running` is cleared under the lock
     * it no longer touches the session; it gives the devices back and frees itself. */
    SDL_Thread *thread = reader->thread;
    SDL_LockMutex(reader->lock);
    SDL_AtomicSet(&reader->running, 0);
    SDL_UnlockMutex(reader->lock);
    poke(reader);
    SDL_DetachThread(thread);
    reader_unref(reader);
}

/* Release on the host, now, every button it still has down from a grabbed mouse: the caller
 * may stop the session's input right after, before the reader gets to it. */
static void release_host_buttons(session_evmouse_reader_t *reader) {
    SDL_LockMutex(reader->lock);
    if (SDL_AtomicGet(&reader->running) && reader->session->input.started) {
        release_host_buttons_locked(reader);
    }
    SDL_UnlockMutex(reader->lock);
}

void session_evmouse_interrupt(session_evmouse_t *mouse) {
    /* The stream is ending: hand the mice back now, and not again. May run off the main thread. */
    if (mouse->reader == NULL) {
        return;
    }
    SDL_AtomicSet(&mouse->reader->interrupted, 1);
    if (SDL_AtomicSet(&mouse->reader->active, 0) != 0) {
        release_host_buttons(mouse->reader);
        poke(mouse->reader);
    }
}

void session_evmouse_disable(session_evmouse_t *mouse) {
    if (mouse->reader != NULL) {
        commons_log_info("EvMouse", "Mouse input paused (screen keyboard)");
        SDL_AtomicSet(&mouse->reader->disabled, 1);
    }
}

void session_evmouse_enable(session_evmouse_t *mouse) {
    if (mouse->reader != NULL) {
        SDL_AtomicSet(&mouse->reader->disabled, 0);
    }
}

void session_evmouse_set_grab(session_evmouse_t *mouse, SDL_bool grab) {
    if (!grab) {
        tv_pointer_show(mouse, "stream not in front");
    }
    session_evmouse_reader_t *reader = mouse->reader;
    if (reader == NULL || (grab && SDL_AtomicGet(&reader->interrupted))) {
        return;
    }
    if (SDL_AtomicSet(&reader->active, grab ? 1 : 0) != (grab ? 1 : 0)) {
        if (!grab) {
            release_host_buttons(reader);
        }
        poke(reader);
    }
}
