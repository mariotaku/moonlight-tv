#include "worker.h"
#include "backend/pcmanager/pclist.h"
#include "backend/pcmanager/priv.h"
#include "app.h"
#include "errors.h"

int worker_quit_app(worker_context_t *context) {
    pcmanager_lock(context->manager);
    const pclist_t *node = pclist_find_by_uuid(context->manager, &context->uuid);
    if (node == NULL) {
        pcmanager_unlock(context->manager);
        return GS_ERROR;
    }
    /* Quitting can take seconds, and a refresh of the host in the meantime frees node->server */
    PSERVER_DATA server = serverdata_clone(node->server);
    /* serverdata_clone() leaves this one out, and the copy ends up in the list below */
    server->isGfe = node->server->isGfe;
    pcmanager_unlock(context->manager);

    GS_CLIENT client = app_gs_client_new(context->app);
    int ret = gs_quit_app(client, server);
    if (ret == GS_OK) {
        SERVER_STATE state = {.code = SERVER_STATE_AVAILABLE};
        pclist_upsert(context->manager, &context->uuid, &state, server);
    } else {
        const char *gs_error = NULL;
        gs_get_error(&gs_error);
        context->error = gs_error != NULL ? strdup(gs_error) : NULL;
        serverdata_free(server);
    }
    gs_destroy(client);
    return ret;
}
