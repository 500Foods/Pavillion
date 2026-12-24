#include "harness.h"
#include "unity.h"


void test_sync_mailboxes_delta_rename(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;
    int before;
    int mid;
    int after;
    int n;

    sync_slot("delta", 0, path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM mailbox m JOIN account_state a ON a.account_id='delta' "
        "WHERE m.ra_id='delta/a1' AND m.id='later' AND m.name='Later' AND a.state='idle'",
        1, "delta", got, sizeof(got)), got);
    before = trace_count("Mailbox/changes");
    TEST_ASSERT_TRUE(before >= 0);
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    TEST_ASSERT_EQUAL_INT(0, fixture_post(api, ca,
        "{\"using\":[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "\"methodCalls\":[[\"Mailbox/set\",{\"accountId\":\"a1\",\"update\":{\"later\":{\"name\":\"Soon\"}}},\"c1\"]]}"));
    mid = trace_count("Mailbox/changes");
    TEST_ASSERT_EQUAL_INT(before, mid);
    n = pav_sync_attempt_count("delta");
    root = call_reply("sync.now", "{\"accountId\":\"delta\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("delta", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM mailbox m JOIN account_state a ON a.account_id='delta' "
        "WHERE m.ra_id='delta/a1' AND m.id='later' AND m.name='Soon' AND m.parent_id='in' AND m.unread=1 "
        "AND a.state='idle'",
        1, "delta", got, sizeof(got)), got);
    after = trace_count("Mailbox/changes");
    TEST_ASSERT_TRUE(after > before);
    TEST_ASSERT_EQUAL_INT(n + 1, pav_sync_attempt_count("delta"));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_mailboxes_delta_rename);
    return UNITY_END();
}
