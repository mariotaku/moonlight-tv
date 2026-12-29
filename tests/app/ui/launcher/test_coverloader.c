#include "e2e_base.h"
#include "ui/launcher/appitem.view.h"
#include "ui/launcher/coverloader.h"
#include "util/path.h"

#define COVERS 6

static const uuidstr_t server = {.data = "00000000-0000-0000-0000-00000000c0de"};
static appitem_styles_t styles;
static appitem_viewholder_t holder;
static coverloader_t *loader;

static void write_covers(void) {
    char *dir = path_cache();
    for (int id = 1; id <= COVERS; id++) {
        char path[4096], name[64];
        SDL_snprintf(name, sizeof(name), "%s_%d", (const char *) &server, id);
        path_join_to(path, sizeof(path), dir, name);
        /* Big enough to still be loading when the next one is requested */
        SDL_Surface *cover = SDL_CreateRGBSurface(0, 1200, 1600, 24, 0xFF, 0xFF00, 0xFF0000, 0);
        SDL_FillRect(cover, NULL, SDL_MapRGB(cover->format, id * 40, 0, 0));
        TEST_ASSERT_EQUAL_INT(0, SDL_SaveBMP(cover, path));
        SDL_FreeSurface(cover);
    }
    free(dir);
}

static lv_obj_t *open_cover(void) {
    write_covers();
    loader = coverloader_new(&app);
    appitem_style_init(&styles);
    memset(&holder, 0, sizeof(holder));
    holder.styles = &styles;
    lv_obj_t *cover = lv_img_create(lv_scr_act());
    holder.title = lv_label_create(cover);
    lv_obj_set_user_data(cover, &holder);
    return cover;
}

static void display(lv_obj_t *cover, int id) {
    coverloader_display(loader, &server, id, cover, 150, 200);
}

/* A cell going through many apps quickly has to end with the cover of the last one, even when that one is in memory
 * already, and so is shown before the requests made earlier are finished. */
void test_last_cover_wins(void) {
    lv_obj_t *cover = open_cover();
    display(cover, 1);
    waitFor(500);
    const void *first = lv_img_get_src(cover);
    TEST_ASSERT_NOT_EQUAL(&styles.defcover_src, first);

    for (int id = 2; id <= COVERS; id++) {
        display(cover, id);
    }
    display(cover, 1);
    TEST_ASSERT_EQUAL_PTR(first, lv_img_get_src(cover));
    waitFor(1500);
    TEST_ASSERT_EQUAL_PTR(first, lv_img_get_src(cover));
    lv_obj_del(cover);
    coverloader_unref(loader);
}

void test_deleted_while_loading(void) {
    lv_obj_t *cover = open_cover();
    for (int id = 1; id <= COVERS; id++) {
        display(cover, id);
    }
    lv_obj_del(cover);
    waitFor(1500);
    coverloader_unref(loader);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {.w = 1280, .h = 720};
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_last_cover_wins);
    RUN_TEST(test_deleted_while_loading);
    return UNITY_END();
}
