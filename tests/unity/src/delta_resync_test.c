#include "harness.h"
#include "unity.h"


/* Lost Email state drops the mail and walks again. Lost Thread state restores threads. */
void test_delta_cannot_calculate_resyncs(void) {
    char path[160];
    char got[192];
    char text[256];
    json_t *root;
    json_t *lines;
    int n;
    int before;
    static const char lost_email[] =
        "{\"cannotEmail\":true,\"emailState\":\"em-9\",\"update\":{\"e1\":{\"subject\":\"Resynced\"}}}";
    static const char keep[] =
        "{\"emailState\":\"em-9\",\"threadState\":\"th-3\",\"update\":{\"e1\":{\"subject\":\"Resynced\"}}}";
    static const char lost_thread[] =
        "{\"cannotThread\":true,\"emailState\":\"em-9\",\"threadState\":\"th-4\","
        "\"update\":{\"e1\":{\"subject\":\"Resynced\"}}}";

    start_email_account("dres", "?emails=3", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='dres/a1'", 3, "dres",
                                                 got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='dres' AND state='idle'", 1, "dres", got, sizeof(got)),
        got);
    wait_push_live("dres");
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("dres/a1", "b0", "blob-b0", 7));
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("dres/a1", "b0"));
    before = trace_count("Email/changes:cannot");
    write_email_delta(lost_email);
    n = pav_sync_attempt_count("dres");
    sync_one("dres");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("dres", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_trace_more("Email/changes:cannot", before),
                                  "fixture did not answer Email/changes with cannotCalculateChanges");
    wait_typed_state(path, "dres", "Email", "em-9");
    TEST_ASSERT_EQUAL_INT(3, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dres/a1'"));
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='dres/a1' AND id='e1'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Resynced", text);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_exists("dres/a1", "b0"));
    root = call_reply("log.tail", "{\"minLevel\":\"warn\",\"subsystems\":[\"sync\"],\"limit\":10000}");
    lines = tail_lines(root);
    TEST_ASSERT_TRUE(lines_contain(lines, "cannot calculate Email"));
    json_decref(root);
    write_email_delta(keep);
    n = pav_sync_attempt_count("dres");
    sync_one("dres");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("dres", n + 1, got, sizeof(got)), got);
    wait_typed_state(path, "dres", "Thread", "th-3");
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='dres/a1' AND type='Email' AND state='em-9'"));
    before = trace_count("Thread/changes:cannot");
    write_email_delta(lost_thread);
    n = pav_sync_attempt_count("dres");
    sync_one("dres");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("dres", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_trace_more("Thread/changes:cannot", before),
                                  "fixture did not answer Thread/changes with cannotCalculateChanges");
    wait_typed_state(path, "dres", "Thread", "th-4");
    TEST_ASSERT_EQUAL_INT(3, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dres/a1'"));
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='dres/a1' AND id='e1'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Resynced", text);
    TEST_ASSERT_TRUE(scalar_int(path, "SELECT count(*) FROM thread WHERE ra_id='dres/a1'") >= 3);
    root = call_reply("log.tail", "{\"minLevel\":\"warn\",\"subsystems\":[\"sync\"],\"limit\":10000}");
    lines = tail_lines(root);
    TEST_ASSERT_TRUE(lines_contain(lines, "cannot calculate Thread"));
    json_decref(root);
    clear_email_overlay();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_delta_cannot_calculate_resyncs);
    return UNITY_END();
}
