#include "harness.h"
#include "unity.h"


/* fetchBodies all, because the fixture dates are outside the 30-day window.
   The body is part of sync.mail. A per-message body.fetch is not started. */
void test_prefetch_ends_body_fetch(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char path[160];
    char body[2048];
    char got[192];
    json_t *root;
    json_t *rows = NULL;
    json_t *item = NULL;
    int n;
    int i;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    clear_email_overlay();
    TEST_ASSERT_EQUAL_INT(0, fixture_email_reset());
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(session_url, sizeof(session_url), "%s/jmap/session?emails=1&contacts=1", url);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(session_url));
    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"%s\",\"username\":\"u\",\"secret\":\"Zq9-sync-pw\","
                 "\"id\":\"bpre\",\"name\":\"Box\",\"caFile\":\"%s\",\"fetchBodies\":\"all\"}",
                 session_url, ca);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bpre' AND state='idle'", 1, "bpre",
                      got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM email WHERE body_state='fetched'", 1, "bpre", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM body_cache WHERE store_version=1"));
    json_decref(rows);
    rows = activity_rows(1);
    item = find_kind(rows, "body.fetch");
    TEST_ASSERT_NULL(item);
    item = find_kind(rows, "sync.mail");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    {
        json_t *prog = json_object_get(item, "progress");

        TEST_ASSERT_NOT_NULL(prog);
        TEST_ASSERT_TRUE(json_integer_value(json_object_get(prog, "total")) >= 1);
        TEST_ASSERT_EQUAL_STRING("bodies", json_string_value(json_object_get(prog, "unit")));
    }
    json_decref(rows);
    (void)i;
    pavillion_stop();
}


/* Header sync stored no blobId, so prefetch asks Email/get and posts a body
   continuation. That continuation used to share kind 4 with push and crash. */
void test_prefetch_email_get_continues(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char path[160];
    char body[2048];
    char got[192];
    json_t *root;
    int n;
    static const char overlay[] =
        "{\"emailState\":\"em-2\",\"threadState\":\"th-2\","
        "\"create\":[{\"id\":\"e9\",\"threadId\":\"t9\",\"mailboxIds\":{\"in\":true},"
        "\"keywords\":{\"$seen\":true},\"size\":1009,\"receivedAt\":\"2023-11-14T22:13:29Z\","
        "\"sentAt\":\"2023-11-14T22:12:59Z\",\"messageId\":[\"<e9@test-a.local>\"],"
        "\"subject\":\"Hello 9\",\"from\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],"
        "\"to\":[{\"name\":\"Andrew\",\"email\":\"andrew@test-a.local\"}],\"cc\":[],\"bcc\":[],"
        "\"replyTo\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],\"preview\":\"preview 9\","
        "\"hasAttachment\":false}],"
        "\"threadUpdate\":[{\"id\":\"t9\",\"emailIds\":[\"e9\"]}]}";

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    clear_email_overlay();
    TEST_ASSERT_EQUAL_INT(0, fixture_email_reset());
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(session_url, sizeof(session_url), "%s/jmap/session?emails=1", url);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(session_url));
    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"%s\",\"username\":\"u\",\"secret\":\"Zq9-sync-pw\","
                 "\"id\":\"bget\",\"name\":\"Box\",\"caFile\":\"%s\",\"fetchBodies\":\"all\"}",
                 session_url, ca);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bget' AND state='idle'", 1, "bget",
                      got, sizeof(got)),
        got);
    write_email_delta(overlay);
    root = call_reply("sync.now", "{\"accountId\":\"bget\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='bget/a1' AND id='e9'", 1, "bget", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='bget/a1' AND id='e9' AND "
                                              "(blob_id IS NULL OR blob_id='')"));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='bget/a1' AND id='e9' AND body_state='fetched'", 1,
                      "bget", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bget' AND state='idle'", 1, "bget",
                      got, sizeof(got)),
        got);
    clear_email_overlay();
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_prefetch_ends_body_fetch);
    RUN_TEST(test_prefetch_email_get_continues);
    return UNITY_END();
}
