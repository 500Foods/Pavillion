#include "harness.h"
#include "unity.h"


void test_net_retry_on_429_with_retry_after(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];
    int retry_count;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    /* The fixture returns 429 immediately. With retry, the next attempt
       hits the same endpoint without ?error= and succeeds. */
    snprintf(full, sizeof(full), "%s/jmap/session?error=429", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 20));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    /* After retry, the server returns 200 from /jmap/session?error=429
       because the second request goes through without the error param.
       Actually: the URL still has ?error=429 on retry. The fixture will
       keep returning 429. So the final status should be 429 and retry_count > 0. */
    TEST_ASSERT_EQUAL_INT(429, req.status_code);
    retry_count = req.retry_count;
    TEST_ASSERT_TRUE(retry_count > 0);
    pav_net_free(req.body_out);
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_retry_on_429_with_retry_after);
    return UNITY_END();
}
