#include "harness.h"
#include "unity.h"


void test_window_initial_default_1200x800(void) {
    json_t *root;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("window.initial", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_object(data));
    TEST_ASSERT_EQUAL_INT(1200, (int)json_integer_value(json_object_get(data, "w")));
    TEST_ASSERT_EQUAL_INT(800, (int)json_integer_value(json_object_get(data, "h")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "maximized")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "x")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "y")));
    json_decref(root);
}


void test_window_report_debounced_write(void) {
    json_t *root;
    json_t *window;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("window.report",
                      "{\"x\":40,\"y\":50,\"w\":1100,\"h\":700,\"maximized\":false}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    window = profile_window();
    TEST_ASSERT_EQUAL_INT(1200, (int)json_integer_value(json_object_get(window, "width")));
    json_decref(window);
    usleep(200000);
    root = call_reply("window.report",
                      "{\"x\":40,\"y\":50,\"w\":1300,\"h\":750,\"maximized\":false}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    window = profile_window();
    TEST_ASSERT_EQUAL_INT(1200, (int)json_integer_value(json_object_get(window, "width")));
    json_decref(window);
    usleep(800000);
    window = profile_window();
    TEST_ASSERT_EQUAL_INT(1300, (int)json_integer_value(json_object_get(window, "width")));
    TEST_ASSERT_EQUAL_INT(750, (int)json_integer_value(json_object_get(window, "height")));
    TEST_ASSERT_EQUAL_INT(40, (int)json_integer_value(json_object_get(window, "x")));
    TEST_ASSERT_EQUAL_INT(50, (int)json_integer_value(json_object_get(window, "y")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(window, "maximized")));
    json_decref(window);
}


void test_window_clamped_to_monitor(void) {
    json_t *root;
    json_t *window;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("window.report",
                      "{\"x\":-400,\"y\":10,\"w\":3000,\"h\":500,\"maximized\":false,"
                      "\"monitors\":[{\"x\":0,\"y\":0,\"w\":1920,\"h\":1080}]}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    pavillion_stop();
    window = profile_window();
    TEST_ASSERT_EQUAL_INT(1920, (int)json_integer_value(json_object_get(window, "width")));
    TEST_ASSERT_EQUAL_INT(500, (int)json_integer_value(json_object_get(window, "height")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(window, "x")));
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(window, "y")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(window, "maximized")));
    json_decref(window);
}


void test_status_reports_host_flags(void) {
    json_t *root;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    setenv("PAVILLION_DEBUG", "1", 1);
    setenv("PAVILLION_SELFTEST", "1", 1);
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("system.status", "{}");
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "debug")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "selftest")));
    json_decref(root);
    pavillion_stop();

    setenv("PAVILLION_DEBUG", "0", 1);
    unsetenv("PAVILLION_SELFTEST");
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("system.status", "{}");
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "debug")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "selftest")));
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_window_initial_default_1200x800);
    RUN_TEST(test_window_report_debounced_write);
    RUN_TEST(test_window_clamped_to_monitor);
    RUN_TEST(test_status_reports_host_flags);
    return UNITY_END();
}
