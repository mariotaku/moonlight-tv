#include "e2e_base.h"
#include "ui/settings/panes/pref_obj.h"

static void check_selection(int fallback, int expected) {
    const pref_dropdown_int_entry_t ints[] = {
        {"One", 1, fallback == 0}, {"Two", 2, fallback == 1},
    };
    const pref_dropdown_int_pair_entry_t pairs[] = {
        {"One", 1, 1, fallback == 0}, {"Two", 2, 2, fallback == 1},
    };
    const pref_dropdown_string_entry_t strings[] = {
        {"One", "one", fallback == 0}, {"Two", "two", fallback == 1},
    };
    int a = 0, b = 0;
    char *value = "unknown";
    lv_obj_t *parent = app.ui.container;

    lv_obj_t *dropdown = pref_dropdown_int(parent, ints, 2, &a, NULL);
    TEST_ASSERT_EQUAL_INT(expected, lv_dropdown_get_selected(dropdown));
    lv_obj_del(dropdown);

    dropdown = pref_dropdown_int_pair(parent, pairs, 2, &a, &b, NULL);
    TEST_ASSERT_EQUAL_INT(expected, lv_dropdown_get_selected(dropdown));
    lv_obj_del(dropdown);

    dropdown = pref_dropdown_string(parent, strings, 2, &value);
    TEST_ASSERT_EQUAL_INT(expected, lv_dropdown_get_selected(dropdown));
    lv_obj_del(dropdown);
}

static void test_no_fallback_selects_first_option(void) {
    check_selection(-1, 0);
}

static void test_first_option_is_fallback(void) {
    check_selection(0, 0);
}

static void test_second_option_is_fallback(void) {
    check_selection(1, 1);
}

void initSettings(app_settings_t *settings) {
    settings->fullscreen = false;
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_no_fallback_selects_first_option);
    RUN_TEST(test_first_option_is_fallback);
    RUN_TEST(test_second_option_is_fallback);
    return UNITY_END();
}
