#include "e2e_base.h"
#include "backend/apploader/apploader.h"
#include "executor.h"

/* More than the threads of the executor, so that the next task has to wait for them */
#define NUM_BLOCKERS 16

static SDL_sem *release;

static int blocker(void *arg) {
    (void) arg;
    return SDL_SemWait(release);
}

static void wait_until_loaded(const apploader_t *loader) {
    for (int i = 0; i < 100 && apploader_state((apploader_t *) loader) == APPLOADER_STATE_LOADING; i++) { waitFor(20); }
}

/* Starting a stream cancels loading the list. It must be possible to load it again when coming back. */
void test_load_after_cancel(void) {
    static const uuidstr_t uuid = {.data = "00000000-0000-0000-0000-000000000001"};
    static const apploader_cb_t no_callbacks;
    apploader_t *loader = apploader_create(&app, &uuid, &no_callbacks, NULL);
    release = SDL_CreateSemaphore(0);
    for (int i = 0; i < NUM_BLOCKERS; i++) {
        executor_submit(app.backend.executor, blocker, NULL, NULL);
    }
    apploader_load(loader);
    TEST_ASSERT_EQUAL_INT(APPLOADER_STATE_LOADING, apploader_state(loader));
    apploader_cancel(loader);
    for (int i = 0; i < NUM_BLOCKERS; i++) { SDL_SemPost(release); }
    wait_until_loaded(loader);
    TEST_ASSERT_EQUAL_INT(APPLOADER_STATE_IDLE, apploader_state(loader));

    /* There is no such host, so an error means that it did run */
    apploader_load(loader);
    wait_until_loaded(loader);
    TEST_ASSERT_EQUAL_INT(APPLOADER_STATE_ERROR, apploader_state(loader));

    apploader_destroy(loader);
    waitFor(50);
    SDL_DestroySemaphore(release);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 800, .h = 720};
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_load_after_cancel);
    return UNITY_END();
}
