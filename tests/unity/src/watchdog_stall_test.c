#include "harness.h"
#include "unity.h"


void test_watchdog_stall_records_silent_thread(void) {
    json_t *root;
    json_t *rows;
    struct timespec ts = {3, 0};
    int slot;
    int found = 0;
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_watchdog_test_limits(100, 1500);
    slot = pav_watchdog_register("probe");
    TEST_ASSERT_TRUE(slot >= 0);
    nanosleep(&ts, NULL);
    pav_log_flush();
    {
        struct timespec wait = {0, 200L * 1000000L};
        nanosleep(&wait, NULL);
    }
    root = call_reply("watchdog.list", "{\"limit\":20}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    rows = json_object_get(json_object_get(root, "data"), "rows");
    TEST_ASSERT_TRUE(json_is_array(rows));
    for (i = 0; i < json_array_size(rows); i++) {
        const char *name = json_string_value(json_object_get(json_array_get(rows, i), "name"));

        if (name != NULL && strcmp(name, "probe") == 0) {
            found = 1;
        }
    }
    TEST_ASSERT_TRUE(found);
    json_decref(root);
    pav_watchdog_unregister(slot);
    pav_watchdog_test_limits(0, 0);
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_watchdog_stall_records_silent_thread);
    return UNITY_END();
}
