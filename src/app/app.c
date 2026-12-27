#include <stdbool.h>
#include <SDL.h>
#include <assert.h>
#include <string.h>
#include "lvgl/lv_sdl_drv_input.h"
#include "lvgl/lv_disp_drv_app.h"
#include "lvgl/util/lv_app_utils.h"

#include "app.h"
#include "config.h"

#include "logging.h"
#include "logging_ext_sdl.h"
#include "logging_ext_ss4s.h"
#include "backend/backend_root.h"
#include "stream/session.h"
#include "ui/root.h"
#include "util/bus.h"
#include "util/user_event.h"
#include "util/i18n.h"

#include "ss4s_modules.h"
#include "ss4s.h"
#include "stream/session_events.h"
#include "ui/fatal_error.h"
#include "app_error.h"
#include "app_session.h"
#include "stream/embed_wrapper.h"

PCONFIGURATION app_configuration = NULL;

static void quit_confirm_cb(lv_event_t *e);

static void libs_init(app_t *app, int argc, char *argv[]);

app_t *global = NULL;


int app_init(app_t *app, app_settings_loader *settings_loader, int argc, char *argv[]) {
    assert(settings_loader != NULL);
    memset(app, 0, sizeof(*app));
    commons_logging_init("moonlight");
    SDL_LogSetOutputFunction(commons_sdl_log, NULL);
    SDL_SetAssertionHandler(app_assertion_handler_abort, NULL);
    SDL_Init(0);
    commons_log_info("APP", "Start Moonlight. Version %s", APP_VERSION);
    settings_loader(&app->settings);
    app->main_thread_id = SDL_ThreadID();
    app->running = true;
    app->focused = false;
#if FEATURE_EMBEDDED_SHELL
    app->embed_version.major = -1;
#endif
    app_configuration = &app->settings;
    if (os_info_get(&app->os_info) == 0) {
        char *info_str = os_info_str(&app->os_info);
        commons_log_info("APP", "System: %s", info_str);
        free(info_str);
    }
    libs_init(app, argc, argv);

    app_init_locale();
    backend_init(&app->backend, app);

#if TARGET_WEBOS
    SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_KEYS_BACK, "true");
    SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_KEYS_EXIT, "true");
    SDL_SetHint(SDL_HINT_WEBOS_CURSOR_SLEEP_TIME, "5000");
    SDL_SetHint(SDL_HINT_WEBOS_CURSOR_FREQUENCY, "60");
    SDL_SetHint(SDL_HINT_WEBOS_CURSOR_CALIBRATION_DISABLE, "true");
    SDL_SetHint(SDL_HINT_WEBOS_HIDAPI_IGNORE_BLUETOOTH_DEVICES, "0x057e/0x0000");
    // webOS 25 and later open the LG Gaming Portal from the gamepad View button; it is never wanted here.
    // The policy also blocks Quick Settings and Input, so keep it off where the Portal does not exist.
    if (app->os_info.version.major >= 10) {
        SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_KEYACTION_LAUNCH_APP, "false");
    }
    if (app->settings.syskey_capture) {
        SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_KEYS_HOME, "true");
        // webOS 8 and later gate the keyboard super key behind its own policy, see
        // https://github.com/webosbrew/SDL-webOS/blob/release-2.30.12-webos.6/include/SDL_hints.h#L2733-L2737
        SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_KEYS_META, "true");
        SDL_SetHint(SDL_HINT_WEBOS_ACCESS_POLICY_RIBBON, "false");
    }
#else
    if (app->settings.syskey_capture) {
        SDL_SetHint(SDL_HINT_GRAB_KEYBOARD, "1");
    }
#endif
    // DO not init video subsystem before NDL/LGNC initialization
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0) {
        commons_log_fatal("APP", "Failed to initialize SDL video subsystem: %s", SDL_GetError());
        return -1;
    }
    // This will occupy SDL_USEREVENT
    SDL_RegisterEvents(1);
    commons_log_info("APP", "UI locale: %s (%s)", i18n_locale(), locstr("[Localized Language]"));

    app_input_init(&app->input, app);

    app_ui_init(&app->ui, app);

    global = app;

    SS4S_PostInit(argc, argv);
    return 0;
}

void app_deinit(app_t *app) {
    app_bus_drain();
    app_session_destroy(app);
    app_streamlist_clear(app);
    free(app->pending_switch.app_name);
    app->pending_switch.app_name = NULL;
    app_ui_close(&app->ui);
    app_ui_deinit(&app->ui);
    app_set_keep_awake(app, false);
    app_input_deinit(&app->input);

    SDL_QuitSubSystem(SDL_INIT_VIDEO);

    backend_destroy(&app->backend);

    settings_save(&app->settings);
    settings_clear(&app->settings);
    free(app->settings.conf_dir);

#if FEATURE_INPUT_LIBCEC
    cec_sdl_deinit(&app->cec);
#endif
    SS4S_Quit();

    SS4S_ModulesListClear(&app->ss4s.modules);
    os_info_clear(&app->os_info);

    _lv_draw_mask_cleanup();

    SDL_Quit();

    commons_logging_deinit();
}

static void app_process_pending_switch(app_t *app);

void app_run_loop(app_t *app) {
    app_process_events(app);
    app_process_pending_switch(app);
    lv_task_handler();
    SDL_Delay(1);
}

#if TARGET_WEBOS
// Handle the webOS remote channel up/down keys by rotating between connections
// that have an ongoing stream. Returns true if the key was consumed.
static bool app_handle_channel_key(app_t *app, SDL_Scancode scancode) {
    int direction;
    if (scancode == SDL_SCANCODE_WEBOS_CH_UP) {
        direction = -1;
    } else if (scancode == SDL_SCANCODE_WEBOS_CH_DOWN) {
        direction = 1;
    } else {
        return false;
    }

    size_t count = app_streamlist_count(app);

    if (app->session != NULL) {
        // Currently streaming: switch to another ongoing stream.
        if (app->has_pending_switch) {
            // A switch is already in progress; ignore further presses until it completes.
            return true;
        }
        if (count < 2) {
            return false;
        }
        uuidstr_t cur_uuid;
        session_get_uuid(app->session, &cur_uuid);
        int cur = app_streamlist_find(app, &cur_uuid, session_get_app_id(app->session));
        if (cur < 0) {
            cur = 0;
        }
        int target = (cur + direction + (int) count) % (int) count;
        if (target == cur) {
            return false;
        }
        const streamlist_entry_t *entry = app_streamlist_at(app, target);
        if (entry == NULL) {
            return false;
        }
        // Remember the target and tear down the current session; the switch
        // completes once the session has been destroyed.
        app->pending_switch.uuid = entry->uuid;
        app->pending_switch.app_id = entry->app_id;
        free(app->pending_switch.app_name);
        app->pending_switch.app_name = entry->app_name != NULL ? strdup(entry->app_name) : NULL;
        app->has_pending_switch = true;
        commons_log_info("Channel", "Switching stream to %s (id %d)", entry->app_name, entry->app_id);
        session_interrupt(app->session, false, STREAMING_INTERRUPT_USER);
        return true;
    }

    // Not streaming (launcher): connect to the most recent ongoing stream.
    if (!app_ui_is_opened(&app->ui) || count == 0) {
        return false;
    }
    const streamlist_entry_t *entry = app_streamlist_at(app, 0);
    if (entry == NULL) {
        return false;
    }
    commons_log_info("Channel", "Connecting to ongoing stream %s (id %d)", entry->app_name, entry->app_id);
    ui_start_streaming(app, &entry->uuid, entry->app_id, entry->app_name);
    return true;
}
#endif

// Complete a pending stream switch now that the previous session is gone.
static void app_process_pending_switch(app_t *app) {
    if (!app->has_pending_switch || app->session != NULL) {
        return;
    }
    app->has_pending_switch = false;
    uuidstr_t uuid = app->pending_switch.uuid;
    int app_id = app->pending_switch.app_id;
    char *app_name = app->pending_switch.app_name;
    app->pending_switch.app_name = NULL;
    ui_start_streaming(app, &uuid, app_id, app_name);
    free(app_name);
}

static int app_event_filter(void *userdata, SDL_Event *event) {
    app_t *app = userdata;
    switch (event->type) {
        case SDL_APP_WILLENTERBACKGROUND: {
            // Interrupt streaming because app will go to background
            if (app_ui_is_opened(&app->ui) && app->session != NULL) {
                session_interrupt(app->session, false, STREAMING_INTERRUPT_BACKGROUND);
            }
            break;
        }
        case SDL_APP_DIDENTERFOREGROUND: {
            lv_obj_invalidate(lv_scr_act());
            break;
        }
        case SDL_WINDOWEVENT: {
            switch (event->window.event) {
                case SDL_WINDOWEVENT_FOCUS_GAINED:
                    app->focused = true;
                    break;
                case SDL_WINDOWEVENT_FOCUS_LOST:
                    commons_log_debug("SDL", "Window event SDL_WINDOWEVENT_FOCUS_LOST");
#if !FEATURE_FORCE_FULLSCREEN
                    if (app_configuration->fullscreen && app_ui_is_opened(&app->ui) && app->session != NULL) {
                        // Interrupt streaming because app will go to background
                        session_interrupt(app->session, false, STREAMING_INTERRUPT_BACKGROUND);
                    }
#endif
                    app->focused = false;
                    break;
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                    lv_app_display_resize(lv_disp_get_default(), event->window.data1, event->window.data2);
                    ui_display_size(&app->ui, (int) event->window.data1, (int) event->window.data2);
                    bus_pushevent(USER_SIZE_CHANGED, NULL, NULL);
                    break;
                case SDL_WINDOWEVENT_HIDDEN:
                    commons_log_debug("SDL", "Window event SDL_WINDOWEVENT_HIDDEN");
                    if (app_configuration->fullscreen && app_ui_is_opened(&app->ui) && app->session != NULL) {
                        // Interrupt streaming because app will go to background
                        session_interrupt(app->session, false, STREAMING_INTERRUPT_BACKGROUND);
                    }
                    break;
                case SDL_WINDOWEVENT_EXPOSED: {
                    lv_obj_invalidate(lv_scr_act());
                    break;
                }
                case SDL_WINDOWEVENT_CLOSE: {
                    if (app_ui_is_opened(&app->ui)) {
                        app_request_exit();
                    }
                    break;
                }
                default:
                    break;
            }
            break;
        }
        case SDL_USEREVENT: {
            if (event->user.code == BUS_INT_EVENT_ACTION) {
                bus_actionfunc actionfn = event->user.data1;
                actionfn(event->user.data2);
            } else if (event->user.code == USER_INPUT_CONTROLLERDB_UPDATED) {
                app_input_handle_event(&app->input, event);
            } else {
                bool handled = backend_dispatch_userevent(&app->backend, event->user.code, event->user.data1,
                                                          event->user.data2);
                handled = handled || ui_dispatch_userevent(app, event->user.code, event->user.data1, event->user.data2);
                if (!handled) {
                    if (event->user.code & USER_EVENT_FLAG_FREE_DATA1 && event->user.data1 != NULL) {
                        free(event->user.data1);
                    }
                    if (event->user.code & USER_EVENT_FLAG_FREE_DATA2 && event->user.data2 != NULL) {
                        free(event->user.data2);
                    }
                }
            }
            break;
        }
        case SDL_QUIT: {
            app_request_exit();
            break;
        }
        case SDL_JOYDEVICEADDED:
        case SDL_JOYDEVICEREMOVED:
        case SDL_CONTROLLERDEVICEADDED:
        case SDL_CONTROLLERDEVICEREMOVED:
        case SDL_CONTROLLERDEVICEREMAPPED: {
            app_input_handle_event(&app->input, event);
            if (app->session != NULL) {
                session_handle_input_event(app->session, event);
                return 0;
            }
            break;
        }
        case SDL_KEYDOWN:
        case SDL_KEYUP:
        case SDL_MOUSEMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEWHEEL:
        case SDL_CONTROLLERAXISMOTION:
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERTOUCHPADDOWN:
        case SDL_CONTROLLERTOUCHPADMOTION:
        case SDL_CONTROLLERTOUCHPADUP:
        case SDL_CONTROLLERSENSORUPDATE:
        case SDL_TEXTINPUT: {
#if TARGET_WEBOS
            if (event->type == SDL_KEYDOWN && !event->key.repeat &&
                (event->key.keysym.scancode == SDL_SCANCODE_WEBOS_CH_UP ||
                 event->key.keysym.scancode == SDL_SCANCODE_WEBOS_CH_DOWN)) {
                if (app_handle_channel_key(app, event->key.keysym.scancode)) {
                    return 0;
                }
            }
#endif
            if (event->type == SDL_MOUSEMOTION) {
                bool updated = app_text_input_state_update(&app->ui.input);
                if (updated && !app->ui.input.text_input_active && app->session != NULL) {
                    session_screen_keyboard_closed(app->session);
                }
            }
            if (!app_ui_is_opened(&app->ui) && app->session != NULL) {
                session_handle_input_event(app->session, event);
                return 0;
            }
            return 1;
        }
        case SDL_FINGERDOWN:
        case SDL_FINGERUP:
        case SDL_FINGERMOTION: {
            if (app->session != NULL) {
                session_handle_input_event(app->session, event);
                return 0;
            }
            return 1;
        }
        default:
            if (event->type == USER_REMOTEBUTTONEVENT) {
                return 1;
            }
            return 0;
    }
    return 0;
}

void app_process_events(app_t *app) {
    SDL_PumpEvents();
    SDL_FilterEvents(app_event_filter, app);
    if (app->session != NULL) {
        session_update_touchpad_tap_hold(app->session);
    }
}

void app_quit_confirm() {
    static const char *btn_txts[] = {translatable("Cancel"), translatable("OK"), ""};
    lv_obj_t *mbox = lv_msgbox_create_i18n(NULL, NULL, locstr("Quit Moonlight?"), btn_txts, false);
    lv_obj_add_event_cb(mbox, quit_confirm_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_center(mbox);
}

void app_request_exit() {
    global->running = false;
}

bool app_is_running() {
    return global->running;
}

bool app_is_decoder_valid(app_t *app) {
    return app->ss4s.selection.video_module != NULL && app->ss4s.selection.audio_module != NULL;
}

#if FEATURE_EMBEDDED_SHELL
bool app_has_embedded(app_t *app) {
    return version_info_valid(&app->embed_version);
}

bool app_decoder_or_embedded_present(app_t *app) {
    return app_is_decoder_valid(app) || app_has_embedded(app);
}
#endif

static void libs_init(app_t *app, int argc, char *argv[]) {
    SS4S_SetLoggingFunction(commons_ss4s_logf);
    int errno;
    if ((errno = SS4S_ModulesList(&app->ss4s.modules, &app->os_info)) != 0) {
        commons_log_error("SS4S", "Can't load modules list: %s", strerror(errno));
    }
    SS4S_ModulePreferences module_preferences = {
            .audio_module = app_configuration->audio_backend,
            .video_module = app_configuration->decoder,
    };
    SS4S_ModulesSelect(&app->ss4s.modules, &module_preferences, &app->ss4s.selection, true);
    commons_log_info("APP", "Video module: %s (requested %s)", SS4S_ModuleInfoGetName(app->ss4s.selection.video_module),
                     module_preferences.video_module);
    commons_log_info("APP", "Audio module: %s (requested %s)", SS4S_ModuleInfoGetName(app->ss4s.selection.audio_module),
                     module_preferences.audio_module);

#if FEATURE_EMBEDDED_SHELL
    if (!app_is_decoder_valid(app)) {
        // Check if moonlight-embedded is installed
        if (embed_check_version(&app->embed_version) == 0) {
            char *embed_version_str = version_info_str(&app->embed_version);
            commons_log_info("APP", "Moonlight Embedded version: %s", embed_version_str);
            free(embed_version_str);
        }
    }
#endif

    SS4S_Config ss4s_config = {
            .audioDriver = SS4S_ModuleInfoGetId(app->ss4s.selection.audio_module),
            .videoDriver = SS4S_ModuleInfoGetId(app->ss4s.selection.video_module),
    };
    SS4S_Init(argc, argv, &ss4s_config);

    SS4S_GetAudioCapabilitiesByCodecs(&app->ss4s.audio_cap, SS4S_AUDIO_PCM_S16LE | SS4S_AUDIO_OPUS);
    SS4S_GetVideoCapabilities(&app->ss4s.video_cap);


#if FEATURE_INPUT_LIBCEC
    cec_sdl_init(&app->cec, "Moonlight");
#endif
}

static void quit_confirm_cb(lv_event_t *e) {
    lv_obj_t *mbox = lv_event_get_current_target(e);
    if (lv_msgbox_get_active_btn(mbox) == 1) {
        app_request_exit();
    } else {
        lv_msgbox_close_async(mbox);
    }
}