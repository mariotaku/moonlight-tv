#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "app_webos.h"

#include <dlfcn.h>
#include <stdlib.h>

#include <SDL.h>
#include <curl/curl.h>

#include "logging.h"

typedef void (*openssl_locking_cb)(int mode, int n, const char *file, int line);

// CRYPTO_LOCK in openssl/crypto.h
#define OPENSSL_MODE_LOCK 1

static SDL_mutex **locks = NULL;

static void locking_cb(int mode, int n, const char *file, int line) {
    (void) file;
    (void) line;
    if (mode & OPENSSL_MODE_LOCK) {
        SDL_LockMutex(locks[n]);
    } else {
        SDL_UnlockMutex(locks[n]);
    }
}

void app_webos_init_curl() {
    // Not thread-safe in older versions of libcurl, so don't leave it to the first request
    curl_global_init(CURL_GLOBAL_DEFAULT);

    // libcurl on older TVs uses OpenSSL 1.0, which is only thread-safe if the program provides locks.
    // See https://curl.se/libcurl/c/threadsafe.html. OpenSSL 1.1 and later don't have these functions.
    int (*num_locks)(void) = dlsym(RTLD_DEFAULT, "CRYPTO_num_locks");
    openssl_locking_cb (*get_callback)(void) = dlsym(RTLD_DEFAULT, "CRYPTO_get_locking_callback");
    void (*set_callback)(openssl_locking_cb) = dlsym(RTLD_DEFAULT, "CRYPTO_set_locking_callback");
    if (num_locks == NULL || get_callback == NULL || set_callback == NULL || get_callback() != NULL) {
        return;
    }
    int count = num_locks();
    // Never freed: other threads may still use OpenSSL while the app exits
    SDL_mutex **mutexes = calloc(count, sizeof(SDL_mutex *));
    if (mutexes == NULL) {
        return;
    }
    for (int i = 0; i < count; i++) {
        mutexes[i] = SDL_CreateMutex();
        if (mutexes[i] == NULL) {
            while (i-- > 0) {
                SDL_DestroyMutex(mutexes[i]);
            }
            free(mutexes);
            return;
        }
    }
    locks = mutexes;
    set_callback(locking_cb);
    commons_log_debug("APP", "Installed %d locks for OpenSSL", count);
}
