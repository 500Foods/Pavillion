#include "harness.h"
#include "unity.h"


void test_sync_locked_keyring_no_retry(void) {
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
    pav_platform_fake_set_locked(0);
    pav_sync_set_poll_ms(3600000);
    snprintf(session_url, sizeof(session_url), "%s/jmap/session", url);
    add_fixture_account("lock", session_url, ca);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='lock' AND state='idle' "
        "AND session_state='state-1'",
        1, "lock", got, sizeof(got)), got);
    n = pav_sync_attempt_count("lock");
    TEST_ASSERT_EQUAL_INT(1, n);

    pav_platform_fake_set_locked(1);
    root = call_reply("sync.now", "{\"accountId\":\"lock\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("lock", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_account_state(path, "lock", "locked", got, sizeof(got)), got);
    usleep(400000);
    TEST_ASSERT_EQUAL_INT(n + 1, pav_sync_attempt_count("lock"));

    pav_platform_fake_set_locked(0);
    root = call_reply("sync.now", "{\"accountId\":\"lock\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("lock", n + 2, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='lock' AND state='idle' "
        "AND session_state='state-1'",
        1, "lock", got, sizeof(got)), got);
    usleep(400000);
    TEST_ASSERT_EQUAL_INT(n + 2, pav_sync_attempt_count("lock"));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_locked_keyring_no_retry);
    return UNITY_END();
}
