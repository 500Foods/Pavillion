#include "harness.h"
#include "unity.h"


void test_net_timeout_ms_one_attempt(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavReq req;
    NetDone done;
    char full[576];
    int64_t ms;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    snprintf(full, sizeof(full), "%s/jmap/session?slow=1", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.timeout_ms = 800;
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    req.on_done = net_done_cb;
    req.user = &done;
    ms = net_mono_ms();
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));
    NET_CHECK(net_wait_done(&done, 3));
    ms = net_mono_ms() - ms;
    TEST_ASSERT_TRUE_MESSAGE(ms < 1800, "short timeout waited for the slow body");
    TEST_ASSERT_EQUAL_INT(0, req.status_code);
    pav_net_free(req.body_out);
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_timeout_ms_one_attempt);
    return UNITY_END();
}
