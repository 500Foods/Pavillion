#include "harness.h"
#include "unity.h"


void test_net_cancel_all_drops_inflight(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavReq req;
    NetDone done;
    char full[576];
    struct timespec pause;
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
    req.timeout_ms = 30000;
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));
    pause.tv_sec = 0;
    pause.tv_nsec = 200000000L;
    nanosleep(&pause, NULL);
    ms = net_mono_ms();
    pav_net_cancel_all();
    NET_CHECK(net_wait_done(&done, 2));
    ms = net_mono_ms() - ms;
    TEST_ASSERT_TRUE_MESSAGE(ms < 1500, "cancel did not drop the transfer");
    TEST_ASSERT_EQUAL_INT(0, req.status_code);
    pav_net_free(req.body_out);

    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.timeout_ms = 30000;
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    req.on_done = net_done_cb;
    req.user = &done;
    ms = net_mono_ms();
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));
    NET_CHECK(net_wait_done(&done, 2));
    ms = net_mono_ms() - ms;
    TEST_ASSERT_TRUE_MESSAGE(ms < 1500, "a request after cancel was still sent");
    TEST_ASSERT_EQUAL_INT(0, req.status_code);
    pav_net_free(req.body_out);
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_cancel_all_drops_inflight);
    return UNITY_END();
}
