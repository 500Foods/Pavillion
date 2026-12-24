#include "harness.h"
#include "unity.h"


/* 2,000 headers, four pages of 500, newest page first. */
void test_email_backfill_pages(void) {
    char path[160];
    char got[192];
    char sql[192];
    json_t *rows;
    json_t *item;
    json_t *prog;
    int64_t hi;
    int64_t lo;
    int hits;

    (void)fixture_email_hold(0);
    g_email_hold = 0;
    msg_watch_begin("back");
    start_email_account("back", "?emails=2000", path, sizeof(path));
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='back/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count_tries(path, sql, 2000, "back", got, sizeof(got), 1200), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='back' AND state='idle'", 1, "back", got, sizeof(got)),
        got);
    hits = msg_watch_end();
    snprintf(got, sizeof(got), "messages_changed hits %d", hits);
    TEST_ASSERT_TRUE_MESSAGE(hits >= 1, got);
    TEST_ASSERT_EQUAL_INT(2000, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='back/a1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='back/a2'"));
    hi = scalar_i64(path, "SELECT received_at FROM email WHERE ra_id='back/a1' AND id='e1999'");
    lo = scalar_i64(path, "SELECT received_at FROM email WHERE ra_id='back/a1' AND id='e0'");
    TEST_ASSERT_TRUE(hi > lo);
    TEST_ASSERT_TRUE(hi != 0 && lo != 0);
    rows = activity_rows(1);
    item = find_sync_act(rows, "back");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    TEST_ASSERT_EQUAL_STRING("Messages", json_string_value(json_object_get(item, "detail")));
    prog = json_object_get(item, "progress");
    TEST_ASSERT_TRUE(json_is_object(prog));
    TEST_ASSERT_EQUAL_INT(2000, (int)json_integer_value(json_object_get(prog, "done")));
    TEST_ASSERT_EQUAL_INT(2000, (int)json_integer_value(json_object_get(prog, "total")));
    TEST_ASSERT_EQUAL_STRING("messages", json_string_value(json_object_get(prog, "unit")));
    json_decref(rows);
    assert_backfill_trace();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_email_backfill_pages);
    return UNITY_END();
}
