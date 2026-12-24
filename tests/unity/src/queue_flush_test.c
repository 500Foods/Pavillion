#include "harness.h"
#include "unity.h"


/* Flags apply locally, then Email/set stores them on the fixture. */
void test_queue_optimistic_then_flush(void) {
    char path[160];
    char got[192];
    json_t *root;

    start_queue_account("qopt", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(1));
    g_proxy_cut = 1;
    root = call_reply("message.set_flags", "{\"ids\":[\"e0\"],\"raId\":\"qopt/a1\",\"seen\":false}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qopt/a1' AND id='e0' AND seen=0"));
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(0));
    g_proxy_cut = 0;
    wait_queue_idle(path, "qopt", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qopt/a1' AND id='e0' AND seen=0"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE status='done'"));
    remove_fixture_account("qopt");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_optimistic_then_flush);
    return UNITY_END();
}
