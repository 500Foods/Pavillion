#include "harness.h"
#include "unity.h"


void test_log_client_rate_limited(void) {
    json_t *root;
    char *text;
    char *at;
    int i;
    int lines = 0;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    /* Start at a fresh second so all 60 land in one window. */
    {
        struct timespec ts;
        time_t start;

        clock_gettime(CLOCK_MONOTONIC, &ts);
        start = ts.tv_sec;
        do {
            usleep(2000);
            clock_gettime(CLOCK_MONOTONIC, &ts);
        } while (ts.tv_sec == start);
    }
    pav_log_client_rate_reset();
    for (i = 0; i < 60; i++) {
        char body[128];

        /* Distinct lines: identical ones would collapse (H-4 Lock). */
        snprintf(body, sizeof(body), "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"rate-line %d\"}", i);
        root = call_reply("log.client", body);
        TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
        json_decref(root);
    }
    usleep(1100000);
    root = call_reply("log.client", "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"rate-after\"}");
    json_decref(root);
    text = read_log();
    for (at = strstr(text, "rate-line"); at != NULL; at = strstr(at + 1, "rate-line")) {
        lines++;
    }
    TEST_ASSERT_EQUAL_INT(50, lines);
    TEST_ASSERT_NOT_NULL(strstr(text, " WARN  ui  log.client dropped 10 lines over 50 per second"));
    TEST_ASSERT_NOT_NULL(strstr(text, "rate-after"));
    free(text);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_log_client_rate_limited);
    return UNITY_END();
}
