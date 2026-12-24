#include "harness.h"
#include "unity.h"


/* Every Email/query after the last oversized page stays within maxObjectsInGet. */
void test_email_batches_respect_max_objects(void) {
    char path[160];
    char got[192];

    start_email_account("elim", "?maxObjectsInGet=2&emails=5", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM email WHERE ra_id='elim/a1'", 5, "elim", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='elim' AND state='idle'", 1, "elim", got, sizeof(got)),
        got);
    assert_limit_trace();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_email_batches_respect_max_objects);
    return UNITY_END();
}
