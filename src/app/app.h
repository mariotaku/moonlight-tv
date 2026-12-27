#pragma once

#include <SDL.h>

#include "config.h"

#include "lvgl.h"
#include "app_settings.h"
#include "backend/pcmanager.h"
#include "libgamestream/client.h"
#include "os_info.h"
#include "array_list.h"
#include "ss4s_modules.h"
#include "ss4s.h"
#include "input/app_input.h"
#include "backend/backend_root.h"
#include "ui/root.h"
#include "app_streamlist.h"

#if FEATURE_INPUT_LIBCEC

#include "cec_sdl.h"
#include "ss4s_modules.h"

#endif

extern app_t *global;

extern PCONFIGURATION app_configuration;
extern pcmanager_t *pcmanager;

typedef struct session_t session_t;
typedef struct app_wakelock_t app_wakelock_t;

typedef int (app_settings_loader)(app_settings_t *settings);

typedef struct app_t {
    bool running, focused;
    SDL_threadID main_thread_id;
    os_info_t os_info;
    app_settings_t settings;
    app_backend_t backend;
    app_input_t input;
    app_ui_t ui;
    struct {
        array_list_t modules;
        SS4S_ModuleSelection selection;
        SS4S_AudioCapabilities audio_cap;
        SS4S_VideoCapabilities video_cap;
    } ss4s;
#if FEATURE_EMBEDDED_SHELL
    version_info_t embed_version;
#endif
#if FEATURE_INPUT_LIBCEC
    cec_sdl_ctx_t cec;
#endif
    app_wakelock_t *wakelock;
    session_t *session;
    // Connections that have an ongoing stream (game still running on the host).
    streamlist_entry_t *streamlist;
    // A stream switch that is waiting for the current session to be torn down.
    bool has_pending_switch;
    struct {
        uuidstr_t uuid;
        int app_id;
        char *app_name;
    } pending_switch;
} app_t;

int app_init(app_t *app, app_settings_loader *settings_loader, int argc, char *argv[]);

void app_deinit(app_t *app);

void app_run_loop(app_t *app);

void app_process_events(app_t *app);

void app_request_exit();

bool app_is_running();

void app_quit_confirm();

bool ui_render_queue_submit(void *data, unsigned int pts);

bool app_is_decoder_valid(app_t *app);

#if FEATURE_EMBEDDED_SHELL
bool app_has_embedded(app_t *app);
bool app_decoder_or_embedded_present(app_t *app);
#else
#define app_decoder_or_embedded_present(app) app_is_decoder_valid(app)
#endif


GS_CLIENT app_gs_client_new(app_t *app);

/**
 * Name the host shows for this device while pairing. Looked up once, on first use; call it from a worker thread.
 * @return Device name, or NULL to use the libgamestream default
 */
const char *app_gs_device_name(app_t *app);

/**
 * Platform specific lookup of the user-visible device name.
 * @return true if a non-empty name was written to buf
 */
bool app_load_device_name(char *buf, size_t size);

void app_set_mouse_grab(app_input_t *input, bool grab);

bool app_get_mouse_relative();

void app_set_keep_awake(app_t *app, bool awake);

void app_set_fullscreen(app_t *app, bool);

void app_open_url(const char *url);

void app_init_locale();

const char *app_get_locale_lang();
