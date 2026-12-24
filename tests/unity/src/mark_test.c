#include "harness.h"
#include "unity.h"


void test_mark_help_round_trip(void) {
    json_t *root;
    json_t *help;
    json_t *row;
    json_t *marks;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    root = call_reply("mark.set", "{\"kind\":\"help\",\"id\":\"introduction\",\"mark\":\"heart\",\"on\":true}");
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_TRUE(json_is_array(marks));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(marks));
    TEST_ASSERT_EQUAL_STRING("heart", json_string_value(json_array_get(marks, 0)));
    json_decref(root);

    root = call_reply("mark.list", "{}");
    assert_ok(root);
    help = json_object_get(json_object_get(root, "data"), "help");
    TEST_ASSERT_TRUE(json_is_array(help));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(help));
    row = json_array_get(help, 0);
    TEST_ASSERT_EQUAL_STRING("introduction", json_string_value(json_object_get(row, "id")));
    json_decref(root);

    root = call_reply("mark.set", "{\"kind\":\"help\",\"id\":\"introduction\",\"mark\":\"star\",\"on\":true,\"extra\":1}");
    assert_call_error(root, "bad_args", "unknown");
    json_decref(root);

    root = call_reply("mark.set", "{\"kind\":\"help\",\"id\":\"introduction\",\"mark\":\"heart\",\"on\":false}");
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(marks));
    json_decref(root);
}


void test_mark_activity_log_watchdog_round_trip(void) {
    json_t *root;
    json_t *marks;
    json_t *rows;
    json_t *lines;
    int64_t id;
    char args[160];
    char path[200];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    snprintf(path, sizeof(path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(11, user_version(path));

    id = pav_activity_begin("export", NULL, "mark me", 0, 0);
    TEST_ASSERT_TRUE(id > 0);
    snprintf(args, sizeof(args), "{\"kind\":\"activity\",\"id\":\"act-%lld\",\"mark\":\"star\",\"on\":true}",
             (long long)id);
    root = call_reply("mark.set", args);
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(marks));
    TEST_ASSERT_EQUAL_STRING("star", json_string_value(json_array_get(marks, 0)));
    json_decref(root);
    pav_activity_end(id, PAV_ACT_DONE, NULL);
    pav_log_flush();
    root = call_reply("activity.list", "{\"includeHistory\":true}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "activities");
    TEST_ASSERT_TRUE(json_array_size(rows) >= 1);
    marks = json_object_get(json_array_get(rows, 0), "marks");
    TEST_ASSERT_TRUE(json_is_array(marks));
    json_decref(root);

    pav_log("core", PAV_INFO, 0, "mark this line");
    pav_log_flush();
    root = call_reply("log.query", "{\"limit\":20,\"session\":\"current\"}");
    assert_ok(root);
    lines = json_object_get(json_object_get(root, "data"), "lines");
    TEST_ASSERT_TRUE(json_array_size(lines) >= 1);
    {
        json_t *line = json_array_get(lines, json_array_size(lines) - 1);
        int64_t seq = json_integer_value(json_object_get(line, "seq"));

        snprintf(args, sizeof(args), "{\"kind\":\"log\",\"id\":\"%lld\",\"mark\":\"heart\",\"on\":true}",
                 (long long)seq);
        json_decref(root);
        root = call_reply("mark.set", args);
        assert_ok(root);
        marks = json_object_get(json_object_get(root, "data"), "marks");
        TEST_ASSERT_EQUAL_STRING("heart", json_string_value(json_array_get(marks, 0)));
        json_decref(root);
        root = call_reply("log.query", "{\"limit\":50,\"session\":\"current\"}");
        assert_ok(root);
        lines = json_object_get(json_object_get(root, "data"), "lines");
        {
            size_t n;
            int found_mark = 0;

            for (n = 0; n < json_array_size(lines); n++) {
                json_t *row = json_array_get(lines, n);

                if (json_integer_value(json_object_get(row, "seq")) == seq) {
                    marks = json_object_get(row, "marks");
                    TEST_ASSERT_TRUE(json_is_array(marks));
                    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(marks));
                    found_mark = 1;
                }
            }
            TEST_ASSERT_TRUE(found_mark);
        }
        json_decref(root);
    }

    pav_watchdog_test_limits(100, 1500);
    {
        int slot = pav_watchdog_register("markprobe");
        struct timespec ts = {1, 600L * 1000000L};

        TEST_ASSERT_TRUE(slot >= 0);
        nanosleep(&ts, NULL);
        pav_log_flush();
        {
            struct timespec wait = {0, 200L * 1000000L};
            nanosleep(&wait, NULL);
        }
        root = call_reply("watchdog.list", "{\"limit\":20}");
        assert_ok(root);
        rows = json_object_get(json_object_get(root, "data"), "rows");
        TEST_ASSERT_TRUE(json_array_size(rows) >= 1);
        {
            int64_t wid = json_integer_value(json_object_get(json_array_get(rows, 0), "id"));

            snprintf(args, sizeof(args), "{\"kind\":\"watchdog\",\"id\":\"%lld\",\"mark\":\"tag\",\"on\":true}",
                     (long long)wid);
            json_decref(root);
            root = call_reply("mark.set", args);
            assert_ok(root);
            json_decref(root);
            root = call_reply("watchdog.list", "{\"limit\":20}");
            assert_ok(root);
            rows = json_object_get(json_object_get(root, "data"), "rows");
            marks = json_object_get(json_array_get(rows, 0), "marks");
            TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(marks));
            TEST_ASSERT_EQUAL_STRING("tag", json_string_value(json_array_get(marks, 0)));
        }
        json_decref(root);
        pav_watchdog_unregister(slot);
    }
    pav_watchdog_test_limits(0, 0);
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_mark_help_round_trip);
    RUN_TEST(test_mark_activity_log_watchdog_round_trip);
    return UNITY_END();
}
