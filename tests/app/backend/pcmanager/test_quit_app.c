#include "e2e_base.h"
#include "backend/pcmanager/pclist.h"
#include "backend/pcmanager/priv.h"
#include "errors.h"

static uuidstr_t uuid;
static int quit_result;
static bool quit_done;

static SERVER_DATA *server_running(int app_id) {
    SERVER_DATA *server = serverdata_new();
    server->uuid = strdup((const char *) &uuid);
    server->hostname = strdup("Test");
    server->paired = true;
    server->isGfe = true;
    server->serverInfo.address = strdup("127.0.0.1");
    server->currentGame = app_id;
    return server;
}

static void upsert_running(int app_id) {
    SERVER_STATE state = {.code = SERVER_STATE_AVAILABLE};
    pclist_upsert(pcmanager, &uuid, &state, server_running(app_id));
}

/* Runs on the worker thread. The host is refreshed while it's still quitting the app, so it reports the app as running,
 * and the data that was in the list is freed. */
int __wrap_gs_quit_app(GS_CLIENT client, PSERVER_DATA server) {
    (void) client;
    upsert_running(5);
    server->currentGame = 0;
    return GS_OK;
}

static void quit_cb(int result, const char *error, const uuidstr_t *id, void *userdata) {
    (void) error;
    (void) id;
    (void) userdata;
    quit_result = result;
    quit_done = true;
}

void test_host_refreshed_while_quitting(void) {
    uuidstr_fromstr(&uuid, "00000000-0000-0000-0000-000000000001");
    upsert_running(5);
    quit_done = false;
    TEST_ASSERT_TRUE(pcmanager_quitapp(pcmanager, &uuid, quit_cb, NULL));
    for (int i = 0; i < 100 && !quit_done; i++) { waitFor(20); }
    TEST_ASSERT_TRUE(quit_done);
    TEST_ASSERT_EQUAL_INT(GS_OK, quit_result);
    TEST_ASSERT_EQUAL_INT(0, pcmanager_server_current_app(pcmanager, &uuid));
    TEST_ASSERT_TRUE(pcmanager_node(pcmanager, &uuid)->server->isGfe);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 800, .h = 720};
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_host_refreshed_while_quitting);
    return UNITY_END();
}
