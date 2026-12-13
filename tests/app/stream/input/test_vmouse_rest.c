#include <string.h>

#include "unity.h"
#include "input/app_input.h"
#include "stream/input/session_input.h"
#include "stream/input/session_virt_mouse.h"

/*
 * Over Bluetooth a controller report can jump from a deflected stick or trigger straight to rest. The deadzone
 * filter zeroes the axes, the virtual mouse no longer intercepts the event, and stream_input_handle_caxis has to
 * reset the virtual mouse itself. The LiSend* calls are left as they are: with no connection they fail harmlessly,
 * and the assertions are on the virtual mouse state.
 */

#define GAMEPAD_INSTANCE_ID 7

static app_input_t app_input;
static stream_input_t input;

void setUp(void) {
    memset(&app_input, 0, sizeof(app_input));
    memset(&input, 0, sizeof(input));
    app_input.max_num_gamepads = 1;
    app_input.gamepads[0].instance_id = GAMEPAD_INSTANCE_ID;
    input.input = &app_input;
    input.stick_deadzone = 15;
    session_input_set_vmouse_active(&input.vmouse, true);
}

void tearDown(void) {
    /* Also stops the repeating mouse move timer, if a failing test left it running. */
    session_input_set_vmouse_active(&input.vmouse, false);
}

static void send_axis(SDL_GameControllerAxis axis, short value) {
    SDL_ControllerAxisEvent event = {.type = SDL_CONTROLLERAXISMOTION, .which = GAMEPAD_INSTANCE_ID, .axis = axis,
            .value = value};
    stream_input_handle_caxis(&input, &event);
}

void testRightStickToRestStopsVirtualMouse(void) {
    send_axis(SDL_CONTROLLER_AXIS_RIGHTX, 30000);
    TEST_ASSERT_NOT_EQUAL_INT(0, input.vmouse.state.x);
    TEST_ASSERT_NOT_EQUAL_INT(0, input.vmouse.timer_id);

    /* A single report straight to rest, without any intermediate deflection */
    send_axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.state.x);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.state.y);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.timer_id);
}

void testRightStickWithinDeadzoneStopsVirtualMouse(void) {
    send_axis(SDL_CONTROLLER_AXIS_RIGHTY, -30000);
    TEST_ASSERT_NOT_EQUAL_INT(0, input.vmouse.state.y);

    send_axis(SDL_CONTROLLER_AXIS_RIGHTY, 1000);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.state.x);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.state.y);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.timer_id);
}

void testTriggerToRestReleasesVirtualMouseButton(void) {
    send_axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 16000);
    TEST_ASSERT_TRUE(input.vmouse.state.r);

    send_axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 0);
    TEST_ASSERT_FALSE(input.vmouse.state.r);
    TEST_ASSERT_FALSE(input.vmouse.state.l);
}

void testRestWithVirtualMouseInactiveLeavesItAlone(void) {
    session_input_set_vmouse_active(&input.vmouse, false);
    send_axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
    TEST_ASSERT_FALSE(session_input_is_vmouse_active(&input.vmouse));
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.state.x);
    TEST_ASSERT_EQUAL_INT(0, input.vmouse.timer_id);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testRightStickToRestStopsVirtualMouse);
    RUN_TEST(testRightStickWithinDeadzoneStopsVirtualMouse);
    RUN_TEST(testTriggerToRestReleasesVirtualMouseButton);
    RUN_TEST(testRestWithVirtualMouseInactiveLeavesItAlone);
    return UNITY_END();
}
