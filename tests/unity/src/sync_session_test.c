#include "harness.h"
#include "unity.h"


void test_sync_session_stored(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char path[160];
    char got[192];
    json_t *rows;
    json_t *item;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    snprintf(session_url, sizeof(session_url), "%s/.well-known/jmap", url);
    add_fixture_account("box", session_url, ca);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='box' AND state='idle' "
        "AND session_state='state-1' AND session_json LIKE '%apiUrl%'",
        1, "box", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT(2, scalar_int(path, "SELECT count(*) FROM remote_account WHERE account_id='box'"));
    TEST_ASSERT_EQUAL_INT(6, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id LIKE 'box/%'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM remote_account WHERE id='box/a1' AND is_personal=1 "
        "AND caps LIKE '%urn:ietf:params:jmap:mail%'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM remote_account WHERE id='box/a2' AND is_personal=1 "
        "AND caps LIKE '%urn:ietf:params:jmap:mail%'"));
    rows = activity_rows(1);
    item = find_sync_act(rows, "box");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    TEST_ASSERT_EQUAL_STRING("Messages", json_string_value(json_object_get(item, "detail")));
    json_decref(rows);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_session_stored);
    return UNITY_END();
}
