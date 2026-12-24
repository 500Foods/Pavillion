#include "harness.h"
#include "unity.h"


/* A cut keeps the op pending. Restore flushes it. */
void test_queue_offline_then_flush(void) {
    char path[160];
    char got[192];
    json_t *root;

    start_queue_account("qoff", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(1));
    g_proxy_cut = 1;
    root = call_reply("message.set_flags", "{\"ids\":[\"e3\"],\"raId\":\"qoff/a1\",\"seen\":false}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qoff/a1' AND id='e3' AND seen=0"));
    TEST_ASSERT_TRUE(scalar_int(path, "SELECT count(*) FROM op_queue WHERE status IN ('pending', 'sending')") >= 1);
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(0));
    g_proxy_cut = 0;
    wait_queue_idle(path, "qoff", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE status='done'"));
    remove_fixture_account("qoff");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_offline_then_flush);
    return UNITY_END();
}
