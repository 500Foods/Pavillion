#include "harness.h"
#include "unity.h"


/* A later sync applies created, updated, and destroyed headers, then folder counts. */
void test_delta_created_updated_destroyed(void) {
    char path[160];
    char got[192];
    char text[256];
    json_t *rows;
    json_t *item;
    json_t *prog;
    int hits;
    static const char overlay[] =
        "{\"emailState\":\"em-2\",\"threadState\":\"th-2\",\"destroy\":[\"e0\"],"
        "\"update\":{\"e1\":{\"keywords\":{\"$flagged\":true},\"mailboxIds\":{\"later\":true}},"
        "\"e2\":{\"keywords\":{\"$seen\":true,\"$answered\":true}}},"
        "\"create\":[{\"id\":\"e9\",\"threadId\":\"t9\",\"mailboxIds\":{\"in\":true},"
        "\"keywords\":{\"$seen\":true},\"size\":1009,\"receivedAt\":\"2023-11-14T22:13:29Z\","
        "\"sentAt\":\"2023-11-14T22:12:59Z\",\"messageId\":[\"<e9@test-a.local>\"],"
        "\"subject\":\"Hello 9\",\"from\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],"
        "\"to\":[{\"name\":\"Andrew\",\"email\":\"andrew@test-a.local\"}],\"cc\":[],\"bcc\":[],"
        "\"replyTo\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],\"preview\":\"preview 9\","
        "\"hasAttachment\":false,\"blobId\":\"b9\"}],"
        "\"threadDestroy\":[\"t0\"],\"threadUpdate\":[{\"id\":\"t9\",\"emailIds\":[\"e9\"]},"
        "{\"id\":\"t1\",\"emailIds\":[\"e1\"]}],"
        "\"mailboxState\":\"mbx-2\",\"mailboxChanges\":[\"in\"],"
        "\"mailbox\":{\"in\":{\"totalEmails\":50,\"unreadEmails\":4},"
        "\"later\":{\"totalEmails\":7,\"unreadEmails\":2}}}";

    start_email_account("dcu", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='dcu/a1'", 4, "dcu", got,
                                                 sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='dcu' AND state='idle'", 1, "dcu", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='dcu/a1' AND type='Email' AND state='em-1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM sync_state WHERE ra_id='dcu/a1' AND type='Thread'"));
    msg_watch_begin("dcu");
    write_email_delta( overlay);
    sync_one("dcu");
    wait_typed_state(path, "dcu", "Email", "em-2");
    hits = msg_watch_end();
    TEST_ASSERT_TRUE(hits >= 1);
    TEST_ASSERT_NOT_NULL(strstr(g_msg_all, "\"e9\""));
    TEST_ASSERT_NOT_NULL(strstr(g_msg_all, "\"destroyed\":[\"e0\"]"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dcu/a1' AND id='e0'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email e JOIN email_mailbox m ON m.email_rowid=e.rowid "
        "WHERE e.ra_id='dcu/a1' AND e.id='e1' AND e.flagged=1 AND e.seen=0 AND m.mailbox_id='later'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='dcu/a1' AND mailbox_id='in' "
        "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='dcu/a1' AND id='e1')"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='dcu/a1' AND id='e2' AND answered=1 AND seen=1"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dcu/a1' AND id='e9'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM mailbox WHERE ra_id='dcu/a1' AND id='in' AND total=50 AND unread=4"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM mailbox WHERE ra_id='dcu/a1' AND id='later' AND total=7 AND unread=2"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM thread WHERE ra_id='dcu/a1' AND id='t0'"));
    scalar_text(path, "SELECT email_ids FROM thread WHERE ra_id='dcu/a1' AND id='t9'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("[\"e9\"]", text);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='dcu/a1' AND type='Thread' AND state='th-2'"));
    rows = activity_rows(1);
    item = find_sync_act_last(rows, "dcu");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("Changes", json_string_value(json_object_get(item, "detail")));
    prog = json_object_get(item, "progress");
    TEST_ASSERT_TRUE(json_is_object(prog));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(prog, "total")));
    json_decref(rows);
    clear_email_overlay();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_delta_created_updated_destroyed);
    return UNITY_END();
}
