#include "harness.h"
#include "unity.h"


void test_net_overall_cap(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq reqs[3];
    NetDone dones[3];
    char full[512];
    int i;
    int count;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/session?slow=1", url);

    /* Set an overall cap of 2, then submit 3 slow requests. */
    pav_net_set_overall_cap(2);

    for (i = 0; i < 3; i++) {
        net_done_init(&dones[i]);
        memset(&reqs[i], 0, sizeof(reqs[i]));
        reqs[i].method = "GET";
        reqs[i].url = full;
        reqs[i].ca_file = ca;
        reqs[i].on_done = net_done_cb;
        reqs[i].user = &dones[i];
        TEST_ASSERT_EQUAL_INT(0, pav_net_request(&reqs[i]));
    }

    count = net_wait_cap(dones, 3, 2, 15);
    NET_CHECK(count == 2);

    for (i = 0; i < 3; i++) {
        NET_CHECK(net_wait_done(&dones[i], 15));
    }
    for (i = 0; i < 3; i++) {
        pav_net_free(reqs[i].body_out);
    }
    pav_net_set_overall_cap(0);
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_overall_cap);
    return UNITY_END();
}
