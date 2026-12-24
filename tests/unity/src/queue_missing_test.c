#include "harness.h"
#include "unity.h"


/* notFound on Email/set drops the op and leaves the local row. */
void test_queue_not_found_dropped(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;

    start_queue_account("qnf", path, sizeof(path), got, sizeof(got));
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    TEST_ASSERT_EQUAL_INT(0, fixture_jmap_ok(api, ca,
        "{\"using\":[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "\"methodCalls\":[[\"Email/set\",{\"accountId\":\"a1\",\"destroy\":[\"e2\"]},\"c1\"]]}",
        "Email/set"));
    root = call_reply("message.set_flags", "{\"ids\":[\"e2\"],\"raId\":\"qnf/a1\",\"flagged\":true}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM op_queue WHERE status='dropped'", 1, "qnf", got, sizeof(got)), got);
    remove_fixture_account("qnf");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_not_found_dropped);
    return UNITY_END();
}
