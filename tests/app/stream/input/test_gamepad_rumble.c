#include "unity.h"
#include "input/app_input.h"
#include "stream/session_priv.h"

static int motors, triggers;

void __wrap_app_input_gamepad_rumble(app_input_t *input, unsigned short slot, unsigned short low, unsigned short high) {
    TEST_ASSERT_EQUAL_INT(1, slot);
    motors = low | high;
}

void __wrap_app_input_gamepad_rumble_triggers(app_input_t *input, unsigned short slot, unsigned short left,
                                              unsigned short right) {
    TEST_ASSERT_EQUAL_INT(1, slot);
    triggers = left | right;
}

void setUp(void) {}
void tearDown(void) {}

static void testSessionStopsRumble(void) {
    app_input_t input = {.max_num_gamepads = 2, .gamepads = {{.instance_id = -1}, {.instance_id = 42}}};
    session_t *session = calloc(1, sizeof(*session));
    session->input.input = &input;
    session->input.session = session;
    session->server = calloc(1, sizeof(*session->server));
    session->mutex = SDL_CreateMutex();
    session->cond = SDL_CreateCond();

    motors = triggers = 1;
    session_destroy(session);
    TEST_ASSERT_EQUAL_INT(0, motors | triggers);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testSessionStopsRumble);
    return UNITY_END();
}
