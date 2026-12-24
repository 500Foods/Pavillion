#include "harness.h"
#include "unity.h"


void test_log_line_format_and_level_filter(void) {
    const char *secret = "pw-fixture-hunter2";
    char *text;

    open_log();
    pav_log("core", PAV_DEBUG, 0, "debug-is-captured");
    pav_log("core", PAV_INFO, 0, "core ready");
    text = read_log();

    /* Every level is captured; the index log_level only filters the view. */
    TEST_ASSERT_NULL(strstr(text, secret));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG core  debug-is-captured\n"));
    assert_one_line(strchr(text, '\n') + 1, " INFO  core  core ready");
    free(text);
}


void test_log_trace_captured_like_other_levels(void) {
    json_t *root = NULL;
    json_t *lines;
    char *text;

    pav_logring_reset();
    pav_log_client_rate_reset();
    open_log();
    pav_log("core", PAV_TRACE, 0, "trace-line");
    pav_log("core", PAV_DEBUG, 0, "debug-line");
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT(0, pav_logring_read(0, PAV_LOGRING_CAP, PAV_TRACE, NULL, &root));
    TEST_ASSERT_NOT_NULL(root);
    lines = json_object_get(root, "lines");
    TEST_ASSERT_TRUE(json_is_array(lines));
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("TRACE", json_string_value(json_object_get(json_array_get(lines, 0), "level")));
    TEST_ASSERT_EQUAL_STRING("trace-line", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    TEST_ASSERT_EQUAL_STRING("debug-line", json_string_value(json_object_get(json_array_get(lines, 1), "text")));
    json_decref(root);
    root = NULL;
    /* minLevel debug leaves TRACE out, as any level above the minimum. */
    TEST_ASSERT_EQUAL_INT(0, pav_logring_read(0, PAV_LOGRING_CAP, PAV_DEBUG, NULL, &root));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(root, "lines")));
    json_decref(root);
    text = read_log();
    TEST_ASSERT_NOT_NULL(strstr(text, " TRACE core  trace-line\n"));
    free(text);
}


void test_log_formats_args_and_literal_percent(void) {
    char *text;

    open_log();
    pav_log("core", PAV_INFO, 0, "100%% done");
    text = read_log();
    assert_one_line(text, " INFO  core  100% done");
    free(text);

    open_log();
    pav_log("core", PAV_INFO, 1, "hello %s", "there");
    text = read_log();
    assert_one_line(text, " INFO  core  hello there");
    free(text);
}


void test_log_two_threads_keep_call_order(void) {
    pthread_t threads[2];
    struct AltArg args[2];
    char *text;
    char *cursor;
    int i;

    g_turn = 0;
    open_log();
    args[0].id = 0;
    args[1].id = 1;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[0], NULL, alt_log_thread, &args[0]));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[1], NULL, alt_log_thread, &args[1]));
    TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[0], NULL));
    TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[1], NULL));

    text = read_log();
    cursor = text;
    for (i = 0; i < ALT_LINES * 2; i++) {
        char tail[64];
        size_t tail_len;

        snprintf(tail, sizeof(tail), " INFO  core  T%d-%02d", i % 2, i / 2);
        tail_len = strlen(tail);
        TEST_ASSERT_TRUE(timestamp_ok(cursor));
        TEST_ASSERT_EQUAL_INT(0, memcmp(cursor + 24, tail, tail_len));
        cursor += 24 + tail_len;
        TEST_ASSERT_EQUAL_CHAR('\n', *cursor);
        cursor++;
    }
    TEST_ASSERT_EQUAL_CHAR('\0', *cursor);
    free(text);
}


void test_log_num_args_mismatch_logs_error(void) {
    char *text;

    open_log();
    pav_log("core", PAV_INFO, 2, "core ready");
    text = read_log();
    TEST_ASSERT_NULL(strstr(text, "core ready"));
    assert_one_line(text, " ERROR log  format specifier count mismatch: format has 0, num_args is 2");
    free(text);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_log_line_format_and_level_filter);
    RUN_TEST(test_log_trace_captured_like_other_levels);
    RUN_TEST(test_log_formats_args_and_literal_percent);
    RUN_TEST(test_log_two_threads_keep_call_order);
    RUN_TEST(test_log_num_args_mismatch_logs_error);
    return UNITY_END();
}
