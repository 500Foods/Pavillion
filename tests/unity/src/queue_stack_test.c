#include "harness.h"
#include "unity.h"


static int fail_build(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    (void)jmap_account_id;
    (void)if_in_state;
    (void)payload;
    (void)method_calls;
    return -1;
}


/* 200 ops that fail before the POST used to re-enter flush until the 512 KB
   stack overflowed. One kick now walks them on one frame. */
void test_queue_flush_many_immediate_failures(void) {
    char path[160];
    char got[192];
    char sql[256];
    int i;

    start_queue_account("qstk", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(0, pav_op_register("test.failbuild", later_apply, fail_build, later_result));
    for (i = 0; i < 200; i++) {
        snprintf(sql, sizeof(sql),
                 "INSERT INTO op_queue (ra_id, kind, payload, base_state, created, not_before, attempts, "
                 "status, undo_payload) VALUES ('qstk/a1', 'test.failbuild', '{\"id\":\"e0\"}', '', %d, 0, 0, "
                 "'pending', '{}')",
                 i + 1);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);
    }
    TEST_ASSERT_EQUAL_INT(200, scalar_int(path, "SELECT count(*) FROM op_queue WHERE kind='test.failbuild' AND status='pending'"));
    pav_opqueue_kick();
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM op_queue WHERE kind='test.failbuild' AND status='failed'", 200, "qstk", got,
        sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM op_queue WHERE kind='test.failbuild' AND status='pending'"));
    remove_fixture_account("qstk");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_queue_flush_many_immediate_failures);
    return UNITY_END();
}
