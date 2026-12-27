#include "unity.h"
#include "app.h"
#include "lvgl/lv_sdl_drv_input.h"

void setUp(void) {
    TEST_ASSERT_EQUAL_INT(0, SDL_Init(SDL_INIT_EVENTS));
}

void tearDown(void) {
    SDL_Quit();
}

void test_wheel_burst_drains_in_one_read_pass(void) {
    app_t app = {0};
    app.ui.app = &app;
    app.ui.input.ui = &app.ui;
    lv_indev_drv_t drv;
    lv_sdl_init_wheel(&drv, &app.ui.input);

    SDL_Event other = {.type = SDL_MOUSEBUTTONDOWN};
    TEST_ASSERT_EQUAL_INT(1, SDL_PushEvent(&other));
    SDL_Event wheel = {.wheel = {.type = SDL_MOUSEWHEEL, .y = 1}};
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_EQUAL_INT(1, SDL_PushEvent(&wheel));
    }

    // LVGL repeats the callback within one timer pass while continue_reading is set.
    lv_indev_data_t data = {0};
    int reads = 0;
    do {
        TEST_ASSERT_LESS_THAN_INT(7, reads);
        drv.read_cb(&drv, &data);
        TEST_ASSERT_EQUAL_INT(0, data.enc_diff);
        reads++;
    } while (data.continue_reading);
    TEST_ASSERT_FALSE(SDL_HasEvent(SDL_MOUSEWHEEL));
    TEST_ASSERT_TRUE(SDL_HasEvent(SDL_MOUSEBUTTONDOWN));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_wheel_burst_drains_in_one_read_pass);
    return UNITY_END();
}
