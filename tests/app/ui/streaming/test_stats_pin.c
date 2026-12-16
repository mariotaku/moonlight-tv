#include "e2e_base.h"
#include "ui/streaming/streaming.controller.h"
#include "stream/video/session_video.h"

#include <stdlib.h>
#include <string.h>

static streaming_controller_t *controller;

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {
        .w = 800,
        .h = 720,
    };
}

/* No session exists in tests, so the overlay is revealed directly instead of through show_overlay() */
static void open_stream(void) {
    streaming_scene_arg_t arg = {.global = &app};
    lv_fragment_t *fragment = lv_fragment_create(&streaming_controller_class, &arg);
    lv_fragment_manager_push(app.ui.fm, fragment, &app.ui.container);
    controller = (streaming_controller_t *) fragment;
    lv_obj_clear_flag(controller->overlay, LV_OBJ_FLAG_HIDDEN);
    lv_group_focus_obj(controller->quit_btn);
    waitFor(50);
}

static void close_stream(void) {
    lv_fragment_manager_pop(app.ui.fm);
    waitFor(50);
    controller = NULL;
}

void test_up_reaches_pin_and_enter_toggles_it(void) {
    open_stream();
    TEST_ASSERT_FALSE(streaming_stats_shown());
    TEST_ASSERT_EQUAL_PTR(controller->quit_btn, lv_group_get_focused(controller->group));

    fakeKeyPress(SDLK_UP);
    TEST_ASSERT_EQUAL_PTR(controller->stats_pin, lv_group_get_focused(controller->group));

    fakeKeyPress(SDLK_RETURN);
    TEST_ASSERT_TRUE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));
    TEST_ASSERT_EQUAL_PTR(lv_layer_top(), lv_obj_get_parent(controller->stats));
    TEST_ASSERT_TRUE(streaming_stats_shown());

    fakeKeyPress(SDLK_RETURN);
    TEST_ASSERT_FALSE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));
    TEST_ASSERT_EQUAL_PTR(controller->overlay, lv_obj_get_parent(controller->stats));
    close_stream();
}

void test_leaving_pin_does_not_toggle_it(void) {
    open_stream();
    fakeKeyPress(SDLK_UP);
    fakeKeyPress(SDLK_RETURN);
    TEST_ASSERT_TRUE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));

    fakeKeyPress(SDLK_DOWN);
    TEST_ASSERT_EQUAL_PTR(controller->quit_btn, lv_group_get_focused(controller->group));
    TEST_ASSERT_TRUE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));

    fakeKeyPress(SDLK_UP);
    fakeKeyPress(SDLK_LEFT);
    TEST_ASSERT_TRUE(lv_group_get_focused(controller->group) != controller->stats_pin);
    TEST_ASSERT_TRUE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));
    close_stream();
}

void test_new_stream_starts_unpinned(void) {
    open_stream();
    lv_obj_add_state(controller->stats_pin, LV_STATE_CHECKED);
    lv_event_send(controller->stats_pin, LV_EVENT_VALUE_CHANGED, NULL);
    TEST_ASSERT_TRUE(streaming_stats_shown());
    close_stream();

    open_stream();
    TEST_ASSERT_FALSE(lv_obj_has_state(controller->stats_pin, LV_STATE_CHECKED));
    TEST_ASSERT_FALSE(streaming_stats_shown());
    close_stream();
}

static void set_pinned(bool pinned) {
    if (pinned) {
        lv_obj_add_state(controller->stats_pin, LV_STATE_CHECKED);
    } else {
        lv_obj_clear_state(controller->stats_pin, LV_STATE_CHECKED);
    }
    lv_event_send(controller->stats_pin, LV_EVENT_VALUE_CHANGED, NULL);
}

static void publish(int epoch, bool has_decoder_latency) {
    streaming_stats_snapshot_t *snapshot = calloc(1, sizeof(*snapshot));
    snapshot->epoch = epoch;
    snapshot->info.format = "H.264";
    snapshot->stats.submittedFrames = 10;
    snapshot->stats.totalFrames = 10;
    snapshot->stats.totalSubmitTimeUs = 10000;
    snapshot->stats.avgDecoderLatency = 5.0f;
    snapshot->info.has_decoder_latency = has_decoder_latency;
    streaming_stats_publish(snapshot);
}

static bool decoder_latency_shown(void) {
    return strncmp(lv_label_get_text(controller->stats_items.vdec_latency), "avg ", 4) == 0;
}

static bool decoder_latency_unavailable(void) {
    return strcmp(lv_label_get_text(controller->stats_items.vdec_latency), "not available") == 0;
}

void test_reopening_stats_does_not_show_previous_decoder_latency(void) {
    open_stream();
    set_pinned(true);
    publish(vdec_stats_epoch(), true);
    TEST_ASSERT_TRUE(decoder_latency_shown());

    set_pinned(false);
    set_pinned(true);
    TEST_ASSERT_TRUE(decoder_latency_unavailable());

    // A sample taken before the reopen arrives late
    publish(vdec_stats_epoch() - 1, true);
    TEST_ASSERT_TRUE(decoder_latency_unavailable());

    publish(vdec_stats_epoch(), true);
    TEST_ASSERT_TRUE(decoder_latency_shown());
    close_stream();
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_up_reaches_pin_and_enter_toggles_it);
    RUN_TEST(test_leaving_pin_does_not_toggle_it);
    RUN_TEST(test_new_stream_starts_unpinned);
    RUN_TEST(test_reopening_stats_does_not_show_previous_decoder_latency);
    return UNITY_END();
}
