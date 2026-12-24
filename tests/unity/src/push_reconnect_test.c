#include "harness.h"
#include "unity.h"


/* A dropped stream reconnects after the first backoff. */
void test_push_reconnect_backoff(void) {
    char path[160];
    char got[192];
    int before;
    int i;
    int64_t start;
    int64_t elapsed;

    start_email_account("pbak", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pbak' AND state='idle'", 1, "pbak", got, sizeof(got)),
        got);
    wait_push_live("pbak");
    before = events_count();
    TEST_ASSERT_TRUE(before >= 1);
    start = pav_now_ms();
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushDrop=1"));
    for (i = 0; i < 50; i++) {
        if (events_count() > before && pav_sync_push_live("pbak")) {
            break;
        }
        usleep(100000);
    }
    elapsed = pav_now_ms() - start;
    TEST_ASSERT_TRUE_MESSAGE(events_count() > before, "EventSource did not reconnect");
    TEST_ASSERT_TRUE(pav_sync_push_live("pbak"));
    TEST_ASSERT_TRUE_MESSAGE(elapsed >= 700, "reconnect skipped the 1 s backoff");
    TEST_ASSERT_TRUE_MESSAGE(elapsed < 4000, "reconnect waited past the first backoff");
    remove_fixture_account("pbak");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_push_reconnect_backoff);
    return UNITY_END();
}
