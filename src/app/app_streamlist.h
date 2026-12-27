#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "uuidstr.h"

typedef struct app_t app_t;

/**
 * An entry in the list of connections that have an ongoing stream.
 *
 * A stream is "ongoing" while the game it belongs to is still running on the
 * host. Disconnecting the client (without quitting the game) keeps the stream
 * ongoing; quitting the game ends it.
 */
typedef struct streamlist_entry_t {
    uuidstr_t uuid;
    int app_id;
    char *app_name;
    struct streamlist_entry_t *next;
} streamlist_entry_t;

/**
 * Add a stream to the list (or move it to the front if it already exists).
 * The front of the list is the most recently used stream.
 * @param app the app instance that owns the list
 * @param uuid the host the stream belongs to
 * @param app_id the app id on the host
 * @param name the app name (copied)
 */
void app_streamlist_add(app_t *app, const uuidstr_t *uuid, int app_id, const char *name);

/**
 * Remove a stream from the list, if present.
 */
void app_streamlist_remove(app_t *app, const uuidstr_t *uuid, int app_id);

/**
 * Number of ongoing streams.
 */
size_t app_streamlist_count(app_t *app);

/**
 * Find the index of a stream, or -1 if not present.
 */
int app_streamlist_find(app_t *app, const uuidstr_t *uuid, int app_id);

/**
 * Get the entry at a given index, or NULL if out of range.
 */
const streamlist_entry_t *app_streamlist_at(app_t *app, int index);

/**
 * Free all entries.
 */
void app_streamlist_clear(app_t *app);
