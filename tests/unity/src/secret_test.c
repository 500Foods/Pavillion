#include "harness.h"
#include "unity.h"


void test_secret_roundtrip(void) {
    char *secret = NULL;

    pav_platform_fake_set_locked(0);
    TEST_ASSERT_EQUAL_INT(0, pav_secret_set("pavillion", "default/a", "Pavillion 001 a", "fixture-secret"));
    TEST_ASSERT_EQUAL_INT(0, pav_secret_get("pavillion", "default/a", &secret));
    TEST_ASSERT_EQUAL_STRING("fixture-secret", secret);
    pav_secret_free(secret);
    TEST_ASSERT_EQUAL_INT(0, pav_secret_delete("pavillion", "default/a"));
}


void test_secret_missing(void) {
    char *secret = NULL;

    pav_platform_fake_set_locked(0);
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING, pav_secret_get("pavillion", "default/missing", &secret));
    TEST_ASSERT_NULL(secret);
}


void test_secret_locked_reports_locked(void) {
    char *secret = NULL;

    pav_platform_fake_set_locked(1);
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_LOCKED, pav_secret_get("pavillion", "default/a", &secret));
    TEST_ASSERT_NULL(secret);
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_LOCKED,
                          pav_secret_set("pavillion", "default/a", "label", "fixture-secret"));
    pav_platform_fake_set_locked(0);
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING, pav_secret_get("pavillion", "default/a", &secret));
}


void test_secret_never_logged(void) {
    char *secret = NULL;

    pav_logring_reset();
    pav_log_client_rate_reset();
    pav_platform_fake_set_locked(0);
    TEST_ASSERT_EQUAL_INT(0, pav_secret_set("pavillion", "default/a", "label", "fixture-secret"));
    TEST_ASSERT_EQUAL_INT(0, pav_secret_get("pavillion", "default/a", &secret));
    pav_secret_free(secret);
    TEST_ASSERT_EQUAL_INT(0, pav_secret_delete("pavillion", "default/a"));
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING, pav_secret_get("pavillion", "default/a", &secret));
    TEST_ASSERT_FALSE(log_has("fixture-secret"));
    TEST_ASSERT_TRUE(log_has("secret missing"));
}


void test_auth_basic_header(void) {
    const PavAuth *auth;
    char err[256];
    PavAccount account = {.username = "alice", .auth = "basic"};
    PavReq req = {.headers = NULL};
    PavSecret secret = {.val = "p@ssw0rd", .len = 0};
    json_t *header;
    const char *value;

    pav_platform_fake_set_locked(0);
    err[0] = '\0';
    auth = pav_auth_for(&account, err, sizeof(err));
    TEST_ASSERT_NOT_NULL(auth);
    TEST_ASSERT_EQUAL_STRING("basic", auth->method);
    TEST_ASSERT_EQUAL_INT(0, auth->apply(&account, &req, &secret));
    TEST_ASSERT_NOT_NULL(req.headers);
    header = json_object_get(req.headers, "Authorization");
    TEST_ASSERT_NOT_NULL(header);
    TEST_ASSERT_TRUE(json_is_string(header));
    value = json_string_value(header);
    TEST_ASSERT_EQUAL_STRING("Basic YWxpY2U6cEBzc3cwcmQ=", value);
    json_decref(req.headers);
}


void test_auth_unknown_method_rejected(void) {
    char err[256];
    PavAccount account = {.username = "alice", .auth = "kerberos"};

    err[0] = '\0';
    TEST_ASSERT_NULL(pav_auth_for(&account, err, sizeof(err)));
    TEST_ASSERT_TRUE(err[0] != '\0');
    TEST_ASSERT_NOT_NULL(strstr(err, "kerberos"));
}


void test_auth_missing_method_rejected(void) {
    char err[256];
    PavAccount account = {.username = "alice", .auth = NULL};

    err[0] = '\0';
    TEST_ASSERT_NULL(pav_auth_for(&account, err, sizeof(err)));
    TEST_ASSERT_TRUE(err[0] != '\0');
}


void test_auth_basic_on_unauthorized_fails(void) {
    const PavAuth *auth;
    char err[256];
    PavAccount account = {.username = "alice", .auth = "basic"};

    err[0] = '\0';
    auth = pav_auth_for(&account, err, sizeof(err));
    TEST_ASSERT_NOT_NULL(auth);
    TEST_ASSERT_EQUAL_INT(-1, auth->on_unauthorized(&account));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_secret_roundtrip);
    RUN_TEST(test_secret_missing);
    RUN_TEST(test_secret_locked_reports_locked);
    RUN_TEST(test_secret_never_logged);
    RUN_TEST(test_auth_basic_header);
    RUN_TEST(test_auth_unknown_method_rejected);
    RUN_TEST(test_auth_missing_method_rejected);
    RUN_TEST(test_auth_basic_on_unauthorized_fails);
    return UNITY_END();
}
