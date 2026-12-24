#include "harness.h"
#include "unity.h"


/* K-Q10: a verified Test of a saved account stores capabilities and the
   checked time; a failed Test leaves them; Add accepts both. */
void test_account_capabilities_stored(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char body[1024];
    char checked[40];
    json_t *root;
    json_t *acct;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    snprintf(body, sizeof(body),
             "{\"kind\":\"jmap\",\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"andrew@test-a.local\","
             "\"secret\":\"testpassword\",\"id\":\"caps\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.add", body);
    assert_ok(root);
    acct = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_size_t(0, json_array_size(json_object_get(acct, "capabilities")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(acct, "capabilitiesChecked")));
    json_decref(root);

    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"andrew@test-a.local\","
             "\"id\":\"caps\",\"secret\":\"\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.test", body);
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    acct = first_account(root);
    TEST_ASSERT_TRUE(caps_has(acct, "mail"));
    TEST_ASSERT_TRUE_MESSAGE(caps_has(acct, "files"), "fixture filenode must be stored as files");
    TEST_ASSERT_TRUE(json_is_string(json_object_get(acct, "capabilitiesChecked")));
    snprintf(checked, sizeof(checked), "%s", json_string_value(json_object_get(acct, "capabilitiesChecked")));
    TEST_ASSERT_EQUAL_size_t(24, strlen(checked));
    TEST_ASSERT_EQUAL_CHAR('Z', checked[23]);
    json_decref(root);

    /* A failed Test leaves both untouched. */
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap?error=401\",\"username\":\"andrew@test-a.local\","
             "\"id\":\"caps\",\"secret\":\"typed\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.test", body);
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.list", "{}");
    acct = first_account(root);
    TEST_ASSERT_TRUE(caps_has(acct, "files"));
    TEST_ASSERT_EQUAL_STRING(checked, json_string_value(json_object_get(acct, "capabilitiesChecked")));
    json_decref(root);

    /* An unsaved Test stores nothing; Add carries the form's values. */
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"u\",\"secret\":\"x\","
        "\"id\":\"form\",\"capabilities\":[\"sieve\",\"mail\",\"bogus\"],"
        "\"capabilitiesChecked\":\"2026-10-19T17:05:00Z\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"u\",\"secret\":\"x\","
        "\"id\":\"bad\",\"capabilitiesChecked\":\"yesterday\"}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.list", "{}");
    acct = json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 1);
    TEST_ASSERT_EQUAL_size_t(2, json_array_size(json_object_get(acct, "capabilities")));
    TEST_ASSERT_EQUAL_STRING("mail", json_string_value(json_array_get(json_object_get(acct, "capabilities"), 0)));
    TEST_ASSERT_EQUAL_STRING("2026-10-19T17:05:00Z", json_string_value(json_object_get(acct, "capabilitiesChecked")));
    json_decref(root);
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_account_capabilities_stored);
    return UNITY_END();
}
