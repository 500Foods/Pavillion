#include "harness.h"
#include "unity.h"


/* Two flag writes on one message become one Email/set. */
void test_queue_coalesces_flags(void) {
    char path[160];
    char got[192];
    json_t *root;
    int before;
    int after;

    start_queue_account("qcoa", path, sizeof(path), got, sizeof(got));
    before = trace_count("Email/set");
    TEST_ASSERT_TRUE(before >= 0);
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(1));
    g_proxy_cut = 1;
    root = call_reply("message.set_flags", "{\"ids\":[\"e0\"],\"raId\":\"qcoa/a1\",\"seen\":false}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM op_queue WHERE status='pending'", 1, "qcoa", got, sizeof(got)), got);
    root = call_reply("message.set_flags", "{\"ids\":[\"e0\"],\"raId\":\"qcoa/a1\",\"flagged\":false}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE kind='email.flags'"));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(0));
    g_proxy_cut = 0;
    wait_queue_idle(path, "qcoa", got, sizeof(got));
    after = trace_count("Email/set");
    TEST_ASSERT_EQUAL_INT(before + 1, after);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='qcoa/a1' AND id='e0' AND seen=0 AND flagged=0"));
    remove_fixture_account("qcoa");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_coalesces_flags);
    return UNITY_END();
}
