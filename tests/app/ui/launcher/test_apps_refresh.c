#include "e2e_base.h"
#include "lv_gridview.h"
#include "ui/launcher/apps.controller.h"
#include "ui/launcher/launcher.controller.h"

#define MAX_CELLS 256

typedef struct {
    lv_obj_t *cells[MAX_CELLS];
    int defocused;
} cells_t;

static apps_fragment_t *apps;
static cells_t before;

/* Stands in for the launcher, which the apps fragment only needs for its focus group. */
static lv_obj_t *launcher_stub_create_obj(lv_fragment_t *self, lv_obj_t *container) {
    ((launcher_fragment_t *) self)->detail_group = lv_group_create();
    lv_obj_t *obj = lv_obj_create(container);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    return obj;
}

static const lv_fragment_class_t launcher_stub_class = {
        .create_obj_cb = launcher_stub_create_obj,
        .instance_size = sizeof(launcher_fragment_t),
};

static void open_apps(void) {
    lv_fragment_t *launcher = lv_fragment_create(&launcher_stub_class, NULL);
    lv_fragment_manager_push(app.ui.fm, launcher, &app.ui.container);
    apps_fragment_arg_t arg = {.global = &app};
    lv_fragment_t *fragment = lv_fragment_create(&apps_controller_class, &arg);
    lv_fragment_manager_replace(launcher->child_manager, fragment, &launcher->obj);
    apps = (apps_fragment_t *) fragment;
    waitFor(50);
}

static apploader_list_t *make_list(int count, const char *prefix, int id_offset, int hidden_from) {
    apploader_list_t *list = calloc(1, sizeof(apploader_list_t) + count * sizeof(apploader_item_t));
    list->count = count;
    list->items = (apploader_item_t *) (list + 1);
    for (int i = 0; i < count; i++) {
        char name[32];
        snprintf(name, sizeof(name), "%s %d", prefix, i);
        list->items[i].base.id = id_offset + i + 1;
        list->items[i].base.name = strdup(name);
        list->items[i].hidden = hidden_from >= 0 && i >= hidden_from;
    }
    return list;
}

/* Hands the list to the same callback the apploader uses, i.e. appload_loaded() */
static void load(apploader_list_t *list) {
    apps->apploader_cb.data(list, apps);
    waitFor(50);
}

static void count_defocus(lv_event_t *e) {
    ((cells_t *) lv_event_get_user_data(e))->defocused++;
}

static cells_t *snapshot_cells(void) {
    memset(&before, 0, sizeof(before));
    for (int i = 0; i < MAX_CELLS; i++) {
        before.cells[i] = lv_gridview_get_item_view(apps->applist, i);
        if (before.cells[i] != NULL) {
            lv_obj_add_event_cb(before.cells[i], count_defocus, LV_EVENT_DEFOCUSED, &before);
        }
    }
    return &before;
}

static int visible_cells(void) {
    int n = 0;
    for (int i = 0; i < MAX_CELLS; i++) {
        n += lv_gridview_get_item_view(apps->applist, i) != NULL;
    }
    return n;
}

static void assert_cells_kept(const cells_t *snapshot) {
    TEST_ASSERT_GREATER_THAN(0, visible_cells());
    for (int i = 0; i < MAX_CELLS; i++) {
        TEST_ASSERT_EQUAL_PTR(snapshot->cells[i], lv_gridview_get_item_view(apps->applist, i));
    }
    TEST_ASSERT_EQUAL_INT(0, snapshot->defocused);
}

static void assert_titles(const char *prefix, int count) {
    for (int i = 0; i < count; i++) {
        lv_obj_t *cell = lv_gridview_get_item_view(apps->applist, i);
        TEST_ASSERT_NOT_NULL(cell);
        char expected[32];
        snprintf(expected, sizeof(expected), "%s %d", prefix, i);
        const appitem_viewholder_t *holder = lv_obj_get_user_data(cell);
        TEST_ASSERT_EQUAL_STRING(expected, lv_label_get_text(holder->title));
    }
}

void test_unchanged_refresh_keeps_cells_focus_and_scroll(void) {
    open_apps();
    load(make_list(40, "Game", 0, -1));
    for (int i = 0; i < 4; i++) {
        lv_obj_scroll_by(apps->applist, 0, -apps->col_height, LV_ANIM_OFF);
    }
    load(make_list(40, "Game", 0, -1));
    TEST_ASSERT_GREATER_THAN(0, lv_obj_get_scroll_y(apps->applist));
    int focus_index = 0;
    while (lv_gridview_get_item_view(apps->applist, focus_index) == NULL) { focus_index++; }
    lv_gridview_focus(apps->applist, focus_index);
    waitFor(500);
    TEST_ASSERT_EQUAL_INT(focus_index, lv_gridview_get_focused_index(apps->applist));
    lv_coord_t scroll_y = lv_obj_get_scroll_y(apps->applist);
    cells_t *snapshot = snapshot_cells();

    load(make_list(40, "Game", 0, -1));
    load(make_list(40, "Game", 0, -1));

    assert_cells_kept(snapshot);
    TEST_ASSERT_EQUAL_INT(focus_index, lv_gridview_get_focused_index(apps->applist));
    TEST_ASSERT_EQUAL_INT(scroll_y, lv_obj_get_scroll_y(apps->applist));
}

void test_changed_count_rebuilds_with_new_data(void) {
    open_apps();
    load(make_list(3, "Old", 0, -1));
    assert_titles("Old", 3);

    load(make_list(4, "New", 0, -1));

    TEST_ASSERT_EQUAL_INT(4, visible_cells());
    assert_titles("New", 4);

    load(make_list(2, "Fewer", 0, -1));

    TEST_ASSERT_EQUAL_INT(2, visible_cells());
    assert_titles("Fewer", 2);
}

void test_changed_id_rebuilds_with_new_data(void) {
    open_apps();
    load(make_list(4, "Old", 0, -1));
    assert_titles("Old", 4);

    load(make_list(4, "New", 100, -1));

    TEST_ASSERT_EQUAL_INT(4, visible_cells());
    assert_titles("New", 4);
    const appitem_viewholder_t *holder = lv_obj_get_user_data(lv_gridview_get_item_view(apps->applist, 0));
    TEST_ASSERT_EQUAL_INT(101, holder->app_id);
}

void test_unchanged_ids_with_new_names_keep_cells_and_rebind(void) {
    open_apps();
    load(make_list(4, "Old", 0, -1));
    cells_t *snapshot = snapshot_cells();

    load(make_list(4, "Renamed", 0, -1));

    assert_cells_kept(snapshot);
    assert_titles("Renamed", 4);
}

void test_hidden_flag_change_rebuilds_to_new_visible_count(void) {
    open_apps();
    load(make_list(4, "Game", 0, 2));
    TEST_ASSERT_EQUAL_INT(2, visible_cells());
    TEST_ASSERT_NULL(lv_gridview_get_item_view(apps->applist, 2));

    load(make_list(4, "Game", 0, -1));

    TEST_ASSERT_EQUAL_INT(4, visible_cells());
    assert_titles("Game", 4);

    load(make_list(4, "Game", 0, 1));

    TEST_ASSERT_EQUAL_INT(1, visible_cells());
    assert_titles("Game", 1);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
    settings->window_state = (window_state_t) {
        .w = 800,
        .h = 720,
    };
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unchanged_refresh_keeps_cells_focus_and_scroll);
    RUN_TEST(test_changed_count_rebuilds_with_new_data);
    RUN_TEST(test_changed_id_rebuilds_with_new_data);
    RUN_TEST(test_unchanged_ids_with_new_names_keep_cells_and_rebind);
    RUN_TEST(test_hidden_flag_change_rebuilds_to_new_visible_count);
    return UNITY_END();
}
