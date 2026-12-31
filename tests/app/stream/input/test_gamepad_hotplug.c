#include "unity.h"
#include "app.h"
#include "stream/session_priv.h"

static int arrivals, removals;

int __wrap_LiSendMultiControllerEvent(short number, short mask, int buttons, unsigned char lt, unsigned char rt,
                                     short lx, short ly, short rx, short ry) {
    if (mask == 0) {
        TEST_ASSERT_EQUAL_INT(0, number);
        TEST_ASSERT_EQUAL_INT(0, buttons | lt | rt | lx | ly | rx | ry);
        removals++;
    }
    return 0;
}

int __wrap_LiSendControllerArrivalEvent(uint8_t number, uint16_t mask, uint8_t type,
                                        uint32_t buttons, uint16_t capabilities) {
    TEST_ASSERT_EQUAL_INT(0, number);
    TEST_ASSERT_EQUAL_INT(1, mask);
    arrivals++;
    return 0;
}

void setUp(void) {
    arrivals = removals = 0;
    TEST_ASSERT_EQUAL_INT(0, SDL_Init(SDL_INIT_GAMECONTROLLER));
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
}

void tearDown(void) {
    SDL_Quit();
}

static void testHotplugSendsArrivalAndRemoval(void) {
    app_t app = {.input = {.max_num_gamepads = 1, .gamepads = {{.instance_id = -1, .gs_id = -1}}}};
    session_t session = {.input = {.started = true, .input = &app.input}};
    app.session = &session;

    SDL_JoystickID previous = -1;
    for (int i = 0; i < 3; i++) {
        int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                              SDL_CONTROLLER_BUTTON_MAX, 0);
        TEST_ASSERT_TRUE(index >= 0);
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
        TEST_ASSERT_NOT_EQUAL(previous, id);
        previous = id;

        app_process_events(&app);
        TEST_ASSERT_EQUAL_INT(id, app.input.gamepads[0].instance_id);
        TEST_ASSERT_EQUAL_INT(i + 1, arrivals);

        if (i == 1) {
            SDL_Joystick *joystick = SDL_GameControllerGetJoystick(app.input.gamepads[0].controller);
            TEST_ASSERT_EQUAL_INT(0, SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1));
            app_process_events(&app);
            TEST_ASSERT_NOT_EQUAL(0, app.input.gamepads[0].buttons);
        }
        TEST_ASSERT_EQUAL_INT(0, SDL_JoystickDetachVirtual(index));
        app_process_events(&app);
        TEST_ASSERT_EQUAL_INT(0, app.input.activeGamepadMask);
        TEST_ASSERT_EQUAL_INT(i + 1, removals);
        TEST_ASSERT_EQUAL_INT(i + 1, arrivals);
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testHotplugSendsArrivalAndRemoval);
    return UNITY_END();
}
