#include "harness.h"
#include "unity.h"


void test_net_per_server_cap(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq reqs[PAV_NET_PER_SERVER_CAP + 1];
    NetDone dones[PAV_NET_PER_SERVER_CAP + 1];
    char full[512];
    int i;
    int count;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/session?slow=1", url);

    for (i = 0; i <= PAV_NET_PER_SERVER_CAP; i++) {
        net_done_init(&dones[i]);
        memset(&reqs[i], 0, sizeof(reqs[i]));
        reqs[i].method = "GET";
        reqs[i].url = full;
        reqs[i].ca_file = ca;
        reqs[i].account_id = NULL;
        reqs[i].on_done = net_done_cb;
        reqs[i].user = &dones[i];
        TEST_ASSERT_EQUAL_INT(0, pav_net_request(&reqs[i]));
    }

    count = net_wait_cap(dones, PAV_NET_PER_SERVER_CAP + 1,
                         PAV_NET_PER_SERVER_CAP, 20);
    NET_CHECK(count == PAV_NET_PER_SERVER_CAP);

    for (i = 0; i <= PAV_NET_PER_SERVER_CAP; i++) {
        NET_CHECK(net_wait_done(&dones[i], 15));
    }
    TEST_ASSERT_EQUAL_INT(1, dones[PAV_NET_PER_SERVER_CAP].hit);

    for (i = 0; i <= PAV_NET_PER_SERVER_CAP; i++) {
        pav_net_free(reqs[i].body_out);
    }
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_per_server_cap);
    return UNITY_END();
}
