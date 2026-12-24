#include "harness.h"
#include "unity.h"


/* First page is the newest headers. A cap of 2 stores e3 before e0. */
void test_email_initial_first_page(void) {
    char path[160];
    char got[192];
    char text[256];
    int64_t hi;
    int64_t lo;
    int hits;

    msg_watch_begin("efirst");
    start_email_account("efirst", "?maxObjectsInGet=2&emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM email WHERE ra_id='efirst/a1'", 4, "efirst", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='efirst' AND state='idle'", 1, "efirst", got,
        sizeof(got)), got);
    hits = msg_watch_end();
    TEST_ASSERT_TRUE(hits >= 1);
    TEST_ASSERT_NOT_NULL(strstr(g_msg_first, "\"e3\""));
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='efirst/a1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='efirst/a2'"));
    hi = scalar_i64(path, "SELECT received_at FROM email WHERE ra_id='efirst/a1' AND id='e3'");
    lo = scalar_i64(path, "SELECT received_at FROM email WHERE ra_id='efirst/a1' AND id='e0'");
    TEST_ASSERT_TRUE(hi > lo);
    TEST_ASSERT_TRUE(hi != 0 && lo != 0);
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='efirst/a1' AND id='e3'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Hello 3", text);
    scalar_text(path, "SELECT from_json FROM email WHERE ra_id='efirst/a1' AND id='e3'", text, sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "ann@example.com"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='efirst/a1' AND id='e0' AND seen=1 AND flagged=1"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='efirst/a1' AND id='e3' AND seen=1 AND flagged=0"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='efirst/a1' AND id='e3' AND body_state='none'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='efirst/a1' AND mailbox_id='in' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='efirst/a1' AND id='e3')"));
    scalar_text(path, "SELECT email_ids FROM thread WHERE ra_id='efirst/a1' AND id='t3'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("[\"e3\"]", text);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email_fts WHERE email_fts MATCH '\"Hello 3\"'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='efirst/a1' AND type='Email' AND state='em-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='efirst/a2' AND type='Email' AND state='em-1'"));
    assert_first_page_trace();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_email_initial_first_page);
    return UNITY_END();
}
