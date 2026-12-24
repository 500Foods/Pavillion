#include "harness.h"
#include "unity.h"


/* After the move has flushed, undo.run applies the inverse and enqueues it. */
void test_undo_after_flush(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;
    int64_t op_id;
    char args[80];

    start_queue_account("qund2", path, sizeof(path), got, sizeof(got));
    root = call_reply("message.move", "{\"ids\":[\"e0\"],\"raId\":\"qund2/a1\",\"mailboxId\":\"later\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    op_id = json_integer_value(json_object_get(data, "opId"));
    TEST_ASSERT_TRUE(op_id > 0);
    json_decref(root);
    wait_queue_idle(path, "qund2", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='qund2/a1' AND mailbox_id='later' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='qund2/a1' AND id='e0')"));
    snprintf(args, sizeof(args), "{\"opId\":%lld}", (long long)op_id);
    root = call_reply("undo.run", args);
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='qund2/a1' AND mailbox_id='in' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='qund2/a1' AND id='e0')"));
    wait_queue_idle(path, "qund2", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='qund2/a1' AND mailbox_id='in' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='qund2/a1' AND id='e0')"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE status='undone'"));
    remove_fixture_account("qund2");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_undo_after_flush);
    return UNITY_END();
}
