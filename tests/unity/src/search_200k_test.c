#include "harness.h"
#include "unity.h"


void test_search_200k_under_100ms(void) {
    CorpusJob job;
    json_t *root;
    struct timespec t0;
    struct timespec t1;
    int64_t elapsed_ms;
    char note[64];

    if (under_valgrind()) {
        TEST_IGNORE_MESSAGE("skipped under valgrind");
    }
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    job.n = 200000;
    job.unique_at = 123456;
    TEST_ASSERT_EQUAL_INT(0, pav_db_call(seed_corpus_job, &job));
    clock_gettime(CLOCK_MONOTONIC, &t0);
    root = call_reply("search.run", "{\"query\":\"zzuniqueq1token\",\"server\":false}");
    clock_gettime(CLOCK_MONOTONIC, &t1);
    assert_ok(root);
    elapsed_ms = (int64_t)(t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
    snprintf(note, sizeof(note), "search took %lld ms", (long long)elapsed_ms);
    TEST_ASSERT_TRUE_MESSAGE(elapsed_ms < 100, note);
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    TEST_ASSERT_EQUAL_STRING(
        "m123456", json_string_value(json_object_get(
                       json_array_get(json_object_get(json_object_get(root, "data"), "messages"), 0), "id")));
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_search_200k_under_100ms);
    return UNITY_END();
}
