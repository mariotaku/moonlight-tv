#include "unity.h"
#include "app.h"
#include "stream/session_priv.h"

static int arrivals, removals;

int __wrap_LiSendMultiControllerEvent(short number, short mask, int buttons, unsigned char lt, unsigned char rt,
                                     short lx, short ly, short rx, short ry) {
    if (mask != 3) {
        TEST_ASSERT_EQUAL_INT(1, mask);
        TEST_ASSERT_EQUAL_INT(1, number);
        TEST_ASSERT_EQUAL_INT(0, buttons | lt | rt | lx | ly | rx | ry);
        removals++;
    }
    return 0;
}

int __wrap_LiSendControllerArrivalEvent(uint8_t number, uint16_t mask, uint8_t type,
                                        uint32_t buttons, uint16_t capabilities) {
    TEST_ASSERT_EQUAL_INT(1, number);
    TEST_ASSERT_EQUAL_INT(3, mask);
    arrivals++;
    return 0;
}

void setUp(void) {
    TEST_ASSERT_EQUAL_INT(0, SDL_Init(SDL_INIT_GAMECONTROLLER));
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
}

void tearDown(void) {
    SDL_Quit();
}

static void testHotplugSendsArrivalAndRemoval(void) {
    // Keep slot 0 occupied so disconnecting slot 1 must preserve another pad.
    app_t app = {.input = {.max_num_gamepads = 2, .activeGamepadMask = 1, .gamepads_count = 1,
                           .gamepads = {{.instance_id = SDL_MAX_SINT32}, {.instance_id = -1, .gs_id = -1}}}};
    session_t session = {.input = {.started = true, .input = &app.input}};
    app.session = &session;

    for (int cycle = 1; cycle <= 3; cycle++) {
        int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                              SDL_CONTROLLER_BUTTON_MAX, 0);
        TEST_ASSERT_TRUE(index >= 0);
        app_process_events(&app);
        TEST_ASSERT_EQUAL_INT(cycle, arrivals);
        TEST_ASSERT_EQUAL_INT(SDL_JoystickGetDeviceInstanceID(index), app.input.gamepads[1].instance_id);
        if (cycle == 2) {
            SDL_Joystick *pad = SDL_GameControllerGetJoystick(app.input.gamepads[1].controller);
            TEST_ASSERT_EQUAL_INT(0, SDL_JoystickSetVirtualButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1));
            app_process_events(&app);
            TEST_ASSERT_NOT_EQUAL(0, app.input.gamepads[1].buttons);
        }
        TEST_ASSERT_EQUAL_INT(0, SDL_JoystickDetachVirtual(index));
        app_process_events(&app);
        TEST_ASSERT_EQUAL_INT(1, app.input.activeGamepadMask);
        TEST_ASSERT_EQUAL_INT(cycle, removals);
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testHotplugSendsArrivalAndRemoval);
    return UNITY_END();
}
