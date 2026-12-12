#include "ui/streaming/streaming.controller.h"
#include "stream/input/session_input.h"

#include "util/bus.h"
#include "util/i18n.h"
#include "logging.h"
#include "input/input_gamepad.h"
#include "app.h"
#include "stream/session_priv.h"

static session_t *current_session = NULL;

static void connection_terminated(int errorCode) {
    if (errorCode == ML_ERROR_GRACEFUL_TERMINATION) {
        session_interrupt(current_session, false, STREAMING_INTERRUPT_HOST);
    } else {
        commons_log_error("Session", "Connection terminated, errorCode = 0x%x", errorCode);
        streaming_error(current_session, 0, "Connection terminated, errorCode = 0x%x", errorCode);
        session_interrupt(current_session, false, STREAMING_INTERRUPT_NETWORK);
    }
}

static void connection_log_message(const char *format, ...) {
    va_list arglist;
    va_start(arglist, format);
    commons_log_vprintf(COMMONS_LOG_LEVEL_INFO, "Limelight", format, arglist);
    va_end(arglist);
}

static void connection_status_update(int status) {
    switch (status) {
        case CONN_STATUS_OKAY:
            commons_log_info("Session", "Connection is okay");
            streaming_notice_show(NULL);
            break;
        case CONN_STATUS_POOR:
            commons_log_warn("Session", "Connection is poor");
            streaming_notice_show(locstr("Unstable connection."));
            break;
        default:
            break;
    }
}

static void connection_stage_failed(int stage, int errorCode) {
    const char *stageName = LiGetStageName(stage);
    commons_log_error("Session", "Connection failed at stage %d (%s), errorCode = %d (%s)", stage, stageName, errorCode,
                      strerror(errorCode));
    streaming_error(current_session, errorCode, "Connection failed at stage %d (%s), errorCode = %d (%s)", stage,
                    stageName, errorCode, strerror(errorCode));
}

static void connection_rumble(unsigned short controllerNumber, unsigned short lowFreqMotor,
                              unsigned short highFreqMotor) {
    app_input_gamepad_rumble(&current_session->app->input, controllerNumber, lowFreqMotor, highFreqMotor);
}

static void connection_rumble_triggers(unsigned short controllerNumber, unsigned short leftTrigger,
                                       unsigned short rightTrigger) {
    app_input_gamepad_rumble_triggers(&current_session->app->input, controllerNumber, leftTrigger, rightTrigger);
}

static void connection_set_motion_event_state(uint16_t controllerNumber, uint8_t motionType, uint16_t reportRateHz) {
    app_input_gamepad_set_motion_event_state(&current_session->app->input, controllerNumber, motionType, reportRateHz);
}

typedef struct adaptive_triggers_event_t {
    app_input_t *input;
    uint16_t controller_number;
    uint8_t event_flags;
    uint8_t type_left;
    uint8_t type_right;
    uint8_t left[DS_EFFECT_PAYLOAD_SIZE];
    uint8_t right[DS_EFFECT_PAYLOAD_SIZE];
} adaptive_triggers_event_t;

static void apply_adaptive_triggers_main(void *userdata) {
    adaptive_triggers_event_t *ev = userdata;
    if (ev == NULL) {
        return;
    }
    app_input_gamepad_set_adaptive_triggers(ev->input, ev->controller_number, ev->event_flags,
                                            ev->type_left, ev->type_right, ev->left, ev->right);
    SDL_free(ev);
}

static void connection_set_controller_led(uint16_t controllerNumber, uint8_t r, uint8_t g, uint8_t b) {
    if (current_session == NULL) {
        return;
    }
    app_input_gamepad_set_controller_led(&current_session->app->input, controllerNumber, r, g, b);
}

static void connection_set_adaptive_triggers(uint16_t controllerNumber, uint8_t eventFlags, uint8_t typeLeft,
                                             uint8_t typeRight, uint8_t *left, uint8_t *right) {
    if (current_session == NULL || current_session->app == NULL || left == NULL || right == NULL) {
        return;
    }
    adaptive_triggers_event_t *ev = SDL_malloc(sizeof(*ev));
    if (ev == NULL) {
        return;
    }
    ev->input = &current_session->app->input;
    ev->controller_number = controllerNumber;
    ev->event_flags = eventFlags;
    ev->type_left = typeLeft;
    ev->type_right = typeRight;
    SDL_memcpy(ev->left, left, sizeof(ev->left));
    SDL_memcpy(ev->right, right, sizeof(ev->right));
    if (!app_bus_post(current_session->app, apply_adaptive_triggers_main, ev)) {
        SDL_free(ev);
    }
}

static void connection_set_hdr(bool hdrEnabled) {
    streaming_set_hdr(current_session, hdrEnabled);
}

CONNECTION_LISTENER_CALLBACKS connection_callbacks = {
        .stageStarting = NULL,
        .stageComplete = NULL,
        .stageFailed = connection_stage_failed,
        .connectionStarted = NULL,
        .connectionTerminated = connection_terminated,
        .logMessage = connection_log_message,
        .rumble = connection_rumble,
        .rumbleTriggers = connection_rumble_triggers,
        .setMotionEventState = connection_set_motion_event_state,
        .setControllerLED = connection_set_controller_led,
        .setAdaptiveTriggers = connection_set_adaptive_triggers,
        .connectionStatusUpdate = connection_status_update,
        .setHdrMode = connection_set_hdr
};


CONNECTION_LISTENER_CALLBACKS *session_connection_callbacks_prepare(session_t *session) {
    current_session = session;
    return &connection_callbacks;
}

void session_connection_callbacks_reset(session_t *session) {
    current_session = NULL;
}