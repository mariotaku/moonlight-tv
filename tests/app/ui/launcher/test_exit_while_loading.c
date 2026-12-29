#include "e2e_base.h"
#include "ui/launcher/appitem.view.h"
#include "ui/launcher/coverloader.h"
#include "util/path.h"

#include <unistd.h>

#define COVERS 12

static const uuidstr_t server = {.data = "00000000-0000-0000-0000-0000000e817e"};
static appitem_styles_t styles;
static appitem_viewholder_t holders[COVERS];

static void write_cover(int id) {
    char *dir = path_cache();
    char path[4096], name[64];
    SDL_snprintf(name, sizeof(name), "%s_%d", (const char *) &server, id);
    path_join_to(path, sizeof(path), dir, name);
    /* Big enough to still be loading when the app exits */
    SDL_Surface *cover = SDL_CreateRGBSurface(0, 1200, 1600, 24, 0xFF, 0xFF00, 0xFF0000, 0);
    TEST_ASSERT_EQUAL_INT(0, SDL_SaveBMP(cover, path));
    SDL_FreeSurface(cover);
    free(dir);
}

/* tearDown() closes the app while the covers are loading. If it hangs, the alarm ends the test. */
void test_exit_while_loading(void) {
    coverloader_t *loader = coverloader_new(&app);
    appitem_style_init(&styles);
    for (int i = 0; i < COVERS; i++) { write_cover(i + 1); }
    for (int i = 0; i < COVERS; i++) {
        lv_obj_t *cover = lv_img_create(lv_scr_act());
        holders[i].styles = &styles;
        holders[i].title = lv_label_create(cover);
        lv_obj_set_user_data(cover, &holders[i]);
        coverloader_display(loader, &server, i + 1, cover, 150, 200);
    }
    coverloader_unref(loader);
    alarm(20);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 1280, .h = 720};
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_exit_while_loading);
    return UNITY_END();
}
