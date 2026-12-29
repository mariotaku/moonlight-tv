#include "e2e_base.h"
#include "backend/apploader/apploader.h"
#include "backend/pcmanager/pclist.h"
#include "backend/pcmanager/priv.h"
#include "errors.h"

static uuidstr_t uuid;
static bool used_list_data, address_ok, loaded, failed;

static void upsert_host(void) {
    SERVER_STATE state = {.code = SERVER_STATE_AVAILABLE};
    SERVER_DATA *server = serverdata_new();
    server->uuid = strdup((const char *) &uuid);
    server->hostname = strdup("Test");
    server->paired = true;
    server->serverInfo.address = strdup("127.0.0.1");
    pclist_upsert(pcmanager, &uuid, &state, server);
}

/* Runs on the worker thread. The host is refreshed during the request, which frees the data that was in the list. */
int __wrap_gs_applist(GS_CLIENT client, const SERVER_DATA *server, PAPP_LIST *list) {
    (void) client;
    used_list_data = server == pcmanager_node(pcmanager, &uuid)->server;
    if (used_list_data) {
        return GS_ERROR;
    }
    upsert_host();
    address_ok = strcmp(server->serverInfo.address, "127.0.0.1") == 0;
    PAPP_LIST app = calloc(1, sizeof(APP_LIST));
    app->id = 1;
    app->name = strdup("App");
    *list = app;
    return GS_OK;
}

static void on_data(apploader_list_t *apps, void *userdata) {
    (void) userdata;
    loaded = apps->count == 1 && apps->items[0].base.id == 1;
    apploader_list_free(apps);
}

static void on_error(int code, const char *error, void *userdata) {
    (void) code;
    (void) error;
    (void) userdata;
    failed = true;
}

void test_host_refreshed_while_loading(void) {
    uuidstr_fromstr(&uuid, "00000000-0000-0000-0000-000000000001");
    upsert_host();
    apploader_cb_t cb = {.data = on_data, .error = on_error};
    apploader_t *loader = apploader_create(global, &uuid, &cb, NULL);
    apploader_load(loader);
    for (int i = 0; i < 100 && !loaded && !failed; i++) { waitFor(20); }
    apploader_destroy(loader);
    TEST_ASSERT_FALSE(used_list_data);
    TEST_ASSERT_TRUE(address_ok);
    TEST_ASSERT_TRUE(loaded);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 800, .h = 720};
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_host_refreshed_while_loading);
    return UNITY_END();
}
