#include "harness.h"
#include "unity.h"


/* One account may use the server cap. A second account on that server
   brings each of them back to the account cap. */
void test_net_lone_account_uses_server_cap(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavReq reqs[5];
    NetDone dones[5];
    char full[512];
    int i;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    pav_net_set_flight_caps(4, 1);
    snprintf(full, sizeof(full), "%s/jmap/session?slow=1", url);

    for (i = 0; i < 4; i++) {
        net_done_init(&dones[i]);
        memset(&reqs[i], 0, sizeof(reqs[i]));
        reqs[i].method = "GET";
        reqs[i].url = full;
        reqs[i].ca_file = ca;
        reqs[i].account_id = "lone";
        reqs[i].on_done = net_done_cb;
        reqs[i].user = &dones[i];
        TEST_ASSERT_EQUAL_INT(0, pav_net_request(&reqs[i]));
    }
    TEST_ASSERT_EQUAL_INT(4, pav_net_effective_account_cap(full, "lone"));

    net_done_init(&dones[4]);
    memset(&reqs[4], 0, sizeof(reqs[4]));
    reqs[4].method = "GET";
    reqs[4].url = full;
    reqs[4].ca_file = ca;
    reqs[4].account_id = "two";
    reqs[4].on_done = net_done_cb;
    reqs[4].user = &dones[4];
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&reqs[4]));
    TEST_ASSERT_EQUAL_INT(1, pav_net_effective_account_cap(full, "lone"));
    TEST_ASSERT_EQUAL_INT(1, pav_net_effective_account_cap(full, "two"));

    for (i = 0; i < 5; i++) {
        NET_CHECK(net_wait_done(&dones[i], 20));
        pav_net_free(reqs[i].body_out);
    }
    pav_net_set_flight_caps(PAV_NET_PER_SERVER_CAP, PAV_NET_PER_ACCOUNT_CAP);
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_lone_account_uses_server_cap);
    return UNITY_END();
}
