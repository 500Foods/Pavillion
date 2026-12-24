#include "harness.h"
#include "unity.h"


void test_sync_401_stops_account(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char path[160];
    char got[192];
    json_t *root;
    int n;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    snprintf(session_url, sizeof(session_url), "%s/jmap/session?error=401", url);
    add_fixture_account("e401", session_url, ca);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_account_state(path, "e401", "error:auth", got, sizeof(got)), got);
    n = pav_sync_attempt_count("e401");
    TEST_ASSERT_TRUE(n >= 1);
    usleep(400000);
    TEST_ASSERT_EQUAL_INT(n, pav_sync_attempt_count("e401"));
    root = call_reply("sync.now", "{\"accountId\":\"e401\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("e401", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_account_state(path, "e401", "error:auth", got, sizeof(got)), got);
    usleep(400000);
    TEST_ASSERT_EQUAL_INT(n + 1, pav_sync_attempt_count("e401"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM account_state WHERE account_id='e401' AND state='error:auth'"));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_401_stops_account);
    return UNITY_END();
}
