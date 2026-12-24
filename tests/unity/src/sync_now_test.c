#include "harness.h"
#include "unity.h"


void test_sync_now_does_nothing(void) {
    json_t *root;
    json_t *data;
    json_t *rows;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("sync.now", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_object(data));
    TEST_ASSERT_EQUAL_INT(0, (int)json_object_size(data));
    json_decref(root);
    root = call_reply("sync.now", "{\"accountId\":\"a-1\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("sync.now", "{\"accountId\":1}");
    assert_call_error(root, "bad_args", "accountId");
    json_decref(root);
    rows = activity_rows(1);
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(rows));
    json_decref(rows);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_now_does_nothing);
    return UNITY_END();
}
