#include "harness.h"
#include "unity.h"


/* A pending flag survives stop and start, then flushes. */
void test_queue_survives_restart(void) {
    char path[160];
    char got[192];
    char dir[512];
    json_t *root;

    start_queue_account("qrst", path, sizeof(path), got, sizeof(got));
    snprintf(dir, sizeof(dir), "%s", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(1));
    g_proxy_cut = 1;
    root = call_reply("message.set_flags", "{\"ids\":[\"e1\"],\"raId\":\"qrst/a1\",\"flagged\":true}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qrst/a1' AND id='e1' AND flagged=1"));
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_cut(0));
    g_proxy_cut = 0;
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    wait_queue_idle(path, "qrst", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='qrst/a1' AND id='e1' AND flagged=1"));
    TEST_ASSERT_TRUE(scalar_int(path, "SELECT count(*) FROM op_queue WHERE status='done'") >= 1);
    remove_fixture_account("qrst");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_survives_restart);
    return UNITY_END();
}
