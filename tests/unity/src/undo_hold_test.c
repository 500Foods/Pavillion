#include "harness.h"
#include "unity.h"


/* undo.run while the move is still pending restores the mailbox and drops the op.
   There is no 5 s hold. The fixture proxy is cut so the flush cannot finish.
   After that failed send the row is pending, and undo drops it. */
void test_undo_within_hold(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;
    int64_t op_id;
    char args[80];
    char sql[160];
    int before;

    start_queue_account("qund", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(1));
    g_proxy_cut = 1;
    before = trace_count("Email/set");
    TEST_ASSERT_TRUE(before >= 0);
    root = call_reply("message.move", "{\"ids\":[\"e0\"],\"raId\":\"qund/a1\",\"mailboxId\":\"later\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    op_id = json_integer_value(json_object_get(data, "opId"));
    TEST_ASSERT_TRUE(op_id > 0);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='qund/a1' AND mailbox_id='later' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='qund/a1' AND id='e0')"));
    snprintf(sql, sizeof(sql),
             "SELECT count(*) FROM op_queue WHERE id=%lld AND status='pending' AND attempts>=1",
             (long long)op_id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "qund", got, sizeof(got)), got);
    snprintf(args, sizeof(args), "{\"opId\":%lld}", (long long)op_id);
    root = call_reply("undo.run", args);
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='qund/a1' AND mailbox_id='in' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='qund/a1' AND id='e0')"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE status='dropped'"));
    TEST_ASSERT_EQUAL_INT(before, trace_count("Email/set"));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(0));
    g_proxy_cut = 0;
    remove_fixture_account("qund");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_undo_within_hold);
    return UNITY_END();
}
