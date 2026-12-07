#include "app_streamlist.h"
#include "app.h"

#include <stdlib.h>
#include <string.h>

static bool entry_matches(const streamlist_entry_t *entry, const uuidstr_t *uuid, int app_id) {
    return uuidstr_t_equals_t(&entry->uuid, uuid) && entry->app_id == app_id;
}

void app_streamlist_add(app_t *app, const uuidstr_t *uuid, int app_id, const char *name) {
    // If the stream is already tracked, move it to the front (most recent) and refresh the name.
    for (streamlist_entry_t **it = &app->streamlist; *it != NULL; it = &(*it)->next) {
        if (entry_matches(*it, uuid, app_id)) {
            streamlist_entry_t *entry = *it;
            if (it != &app->streamlist) {
                // Unlink from the current position and re-link at the front.
                *it = entry->next;
                entry->next = app->streamlist;
                app->streamlist = entry;
            }
            // Refresh the name.
            free(entry->app_name);
            entry->app_name = name != NULL ? strdup(name) : NULL;
            return;
        }
    }

    // Not present: create a new entry at the front.
    streamlist_entry_t *entry = malloc(sizeof(*entry));
    if (entry == NULL) {
        return;
    }
    entry->uuid = *uuid;
    entry->app_id = app_id;
    entry->app_name = name != NULL ? strdup(name) : NULL;
    entry->next = app->streamlist;
    app->streamlist = entry;
}

void app_streamlist_remove(app_t *app, const uuidstr_t *uuid, int app_id) {
    for (streamlist_entry_t **it = &app->streamlist; *it != NULL; it = &(*it)->next) {
        if (entry_matches(*it, uuid, app_id)) {
            streamlist_entry_t *entry = *it;
            *it = entry->next;
            free(entry->app_name);
            free(entry);
            return;
        }
    }
}

size_t app_streamlist_count(app_t *app) {
    size_t count = 0;
    for (const streamlist_entry_t *entry = app->streamlist; entry != NULL; entry = entry->next) {
        count++;
    }
    return count;
}

int app_streamlist_find(app_t *app, const uuidstr_t *uuid, int app_id) {
    int index = 0;
    for (const streamlist_entry_t *entry = app->streamlist; entry != NULL; entry = entry->next, index++) {
        if (entry_matches(entry, uuid, app_id)) {
            return index;
        }
    }
    return -1;
}

const streamlist_entry_t *app_streamlist_at(app_t *app, int index) {
    if (index < 0) {
        return NULL;
    }
    const streamlist_entry_t *entry = app->streamlist;
    while (entry != NULL && index > 0) {
        entry = entry->next;
        index--;
    }
    return entry;
}

void app_streamlist_clear(app_t *app) {
    streamlist_entry_t *entry = app->streamlist;
    while (entry != NULL) {
        streamlist_entry_t *next = entry->next;
        free(entry->app_name);
        free(entry);
        entry = next;
    }
    app->streamlist = NULL;
}
