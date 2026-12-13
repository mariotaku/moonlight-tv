#include "e2e_base.h"
#include "ui/streaming/streaming.controller.h"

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

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_up_reaches_pin_and_enter_toggles_it);
    RUN_TEST(test_leaving_pin_does_not_toggle_it);
    RUN_TEST(test_new_stream_starts_unpinned);
    return UNITY_END();
}
