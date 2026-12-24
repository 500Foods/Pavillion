#include "harness.h"
#include "unity.h"


/* A stale ifInState runs delta, reapplies the flag, and flushes. */
void test_queue_state_mismatch_reapplies(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;

    start_queue_account("qmis", path, sizeof(path), got, sizeof(got));
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    TEST_ASSERT_EQUAL_INT(0, fixture_jmap_ok(api, ca,
        "{\"using\":[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "\"methodCalls\":[[\"Email/set\",{\"accountId\":\"a1\",\"update\":{\"e1\":{\"keywords/$answered\":true}}},\"c1\"]]}",
        "Email/set"));
    root = call_reply("message.set_flags", "{\"ids\":[\"e0\"],\"raId\":\"qmis/a1\",\"seen\":false}");
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "qmis", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qmis/a1' AND id='e0' AND seen=0"));
    TEST_ASSERT_TRUE(trace_count("Email/set:stateMismatch") >= 1);
    remove_fixture_account("qmis");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_state_mismatch_reapplies);
    return UNITY_END();
}
