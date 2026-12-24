#include "harness.h"
#include "unity.h"


/* An account already in the profile does not open a Session at boot.
   sync.now is what starts it. An account added after start still connects
   on its own; the other sync tests cover that path. */
void test_sync_boot_waits_for_page(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    char session_url[512];
    char path[512];
    char *text;
    char *out;
    json_t *doc;
    json_t *accounts;
    json_t *acct;
    json_t *root;
    char got[96];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    snprintf(session_url, sizeof(session_url), "%s/jmap/session", url);
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pavillion_stop();
    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    text = slurp(path);
    doc = json_loads(text, 0, NULL);
    free(text);
    TEST_ASSERT_NOT_NULL(doc);
    accounts = json_object_get(doc, "accounts");
    TEST_ASSERT_TRUE(json_is_array(accounts));
    acct = json_object();
    TEST_ASSERT_NOT_NULL(acct);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "id", json_string("boot")));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "kind", json_string("jmap")));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "name", json_string("Boot")));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "sessionUrl", json_string(session_url)));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "username", json_string("u")));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(acct, "enabled", json_true()));
    TEST_ASSERT_EQUAL_INT(0, json_array_append_new(accounts, acct));
    out = json_dumps(doc, 0);
    json_decref(doc);
    TEST_ASSERT_NOT_NULL(out);
    write_text(path, out);
    free(out);

    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    TEST_ASSERT_EQUAL_INT(0, pav_sync_attempt_count("boot"));
    root = call_reply("sync.now", "{}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("boot", 1, got, sizeof(got)), got);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_boot_waits_for_page);
    return UNITY_END();
}
