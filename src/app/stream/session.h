#pragma once

#include <stdbool.h>

#include "backend/pcmanager.h"

enum STREAMING_STATE {
    STREAMING_NONE,
    STREAMING_CONNECTING,
    STREAMING_STREAMING,
    STREAMING_DISCONNECTING,
    STREAMING_ERROR
};
typedef enum STREAMING_STATE STREAMING_STATE;

typedef enum streaming_interrupt_reason_t {
    STREAMING_INTERRUPT_USER,
    STREAMING_INTERRUPT_BACKGROUND,
    STREAMING_INTERRUPT_QUIT,
    STREAMING_INTERRUPT_HOST,
    STREAMING_INTERRUPT_ERROR = 0x1000,
    STREAMING_INTERRUPT_WATCHDOG,
    STREAMING_INTERRUPT_NETWORK,
    STREAMING_INTERRUPT_DECODER,
} streaming_interrupt_reason_t;

typedef struct VIDEO_STATS {
    uint32_t totalFrames;
    uint32_t receivedFrames;
    uint32_t networkDroppedFrames;
    uint32_t submittedFrames;
    uint32_t totalReassemblyTimeUs;
    uint32_t totalSubmitTimeUs;
    unsigned long measurementStartTimestamp;
    uint32_t totalCaptureLatency;
    float totalFps;
    float receivedFps;
    float decodedFps;
    float avgDecoderLatency;
    uint32_t rtt, rttVariance;
} VIDEO_STATS;

typedef struct VIDEO_INFO {
    const char *format;
    int width;
    int height;
    bool has_host_latency;
    bool has_decoder_latency;
} VIDEO_INFO;

typedef struct AUDIO_INFO {
    const char *format;
    const char* channels;
} AUDIO_INFO;

typedef struct session_config_t {
    STREAM_CONFIGURATION stream;
    bool sops;
    bool view_only;
    bool local_audio;
    bool hardware_mouse;
    bool vmouse;
    int touchpad_mode;
    int touchpad_speed;
    bool touchpad_multitouch;
    bool touchpad_natural_scroll;
    uint8_t stick_deadzone;
} session_config_t;

extern int streaming_errno;
extern char streaming_errmsg[];

typedef struct app_t app_t;
typedef struct app_settings_t app_settings_t;
typedef struct session_t session_t;

session_t *session_create(app_t *app, const app_settings_t *config, const SERVER_DATA *server, const APP_LIST *gs_app);

void session_destroy(session_t *session);

void session_interrupt(session_t *session, bool quitapp, streaming_interrupt_reason_t reason);

// Accessors for the stream identity of a session (used to track ongoing streams).
void session_get_uuid(const session_t *session, uuidstr_t *out);
int session_get_app_id(const session_t *session);
const char *session_get_app_name(const session_t *session);
bool session_get_quitapp(const session_t *session);

bool session_start_input(session_t *session);

void session_stop_input(session_t *session);

bool session_has_input(session_t *session);

void session_toggle_vmouse(session_t *session);

void session_screen_keyboard_opened(session_t *session);

void session_screen_keyboard_closed(session_t *session);

void session_set_mouse_grab(session_t *session, bool grab);

/**
 * Tell the video backend whether the stats overlay needs decoder stats. Safe from any thread and while the player
 * is not open (the value is applied once it opens).
 */
void session_set_video_stats_enabled(session_t *session, bool enabled);

bool session_accepting_input(session_t *session);

void streaming_display_size(session_t *session, short width, short height);

void streaming_enter_fullscreen(session_t *session);

void streaming_enter_overlay(session_t *session, int x, int y, int w, int h);

void streaming_set_hdr(session_t *session, bool hdr);

void streaming_error(session_t *session, int code, const char *fmt, ...);
