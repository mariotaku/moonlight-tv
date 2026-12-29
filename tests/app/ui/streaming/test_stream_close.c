#include "e2e_base.h"
#include "ui/streaming/streaming.controller.h"
#include "util/user_event.h"

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 800, .h = 720};
}

/* The host, the network or a key combination can end the stream while the user is typing */
void test_closes_on_screen_keyboard(void) {
    streaming_scene_arg_t arg = {.global = &app};
    lv_fragment_t *fragment = lv_fragment_create(&streaming_controller_class, &arg);
    lv_fragment_manager_push(app.ui.fm, fragment, &app.ui.container);
    app_start_text_input(&app.ui.input, 0, 0, 100, 40);
    waitFor(50);
    TEST_ASSERT_TRUE(SDL_IsTextInputActive());

    lv_fragment_manager_send_event(app.ui.fm, USER_STREAM_CLOSE, NULL);
    waitFor(50);
    TEST_ASSERT_FALSE(SDL_IsTextInputActive());

    lv_fragment_manager_send_event(app.ui.fm, USER_STREAM_FINISHED, NULL);
    waitFor(50);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_closes_on_screen_keyboard);
    return UNITY_END();
}
