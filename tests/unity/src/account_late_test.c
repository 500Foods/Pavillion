#include "harness.h"
#include "unity.h"


void test_account_test_late_reply_is_dropped(void) {
    json_t *data = NULL;
    PavError err;
    int rc;

    /* The fixture holds ?slow=1 for 2 s; the waiter gives up after 300 ms. */
    pav_account_set_wait_ms(300);
    rc = fixture_account_test("/jmap/session?slow=1", &data, &err);
    pav_account_set_wait_ms(0);
    TEST_ASSERT_NOT_EQUAL_INT(0, rc);
    TEST_ASSERT_NULL(data);
    TEST_ASSERT_EQUAL_STRING("network", err.code);
    TEST_ASSERT_NOT_NULL(strstr(err.message, "timed out"));

    /* The late reply landed in live memory and was dropped; the next test works. */
    rc = fixture_account_test("/.well-known/jmap", &data, &err);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    json_decref(data);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_account_test_late_reply_is_dropped);
    return UNITY_END();
}
