#include "harness.h"
#include "unity.h"


/* A flushed permanent delete cannot be undone. */
void test_undo_destroy_after_flush_conflicts(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;
    int64_t op_id;
    char args[80];

    start_queue_account("qund3", path, sizeof(path), got, sizeof(got));
    root = call_reply("message.delete", "{\"ids\":[\"e0\"],\"raId\":\"qund3/a1\",\"permanent\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    op_id = json_integer_value(json_object_get(data, "opId"));
    TEST_ASSERT_TRUE(op_id > 0);
    json_decref(root);
    wait_queue_idle(path, "qund3", got, sizeof(got));
    snprintf(args, sizeof(args), "{\"opId\":%lld}", (long long)op_id);
    root = call_reply("undo.run", args);
    assert_call_error(root, "conflict", "cannot undo");
    json_decref(root);
    remove_fixture_account("qund3");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_undo_destroy_after_flush_conflicts);
    return UNITY_END();
}
