#include "harness.h"
#include "unity.h"


void test_log_repeats_flush_on_idle(void) {
    char *text;
    int i;

    open_log();
    for (i = 0; i < 3; i++) {
        pav_log("http", PAV_ERROR, 0, "error-repeat");
    }
    usleep(1500000);
    /* The idle summary went out; the same line now starts a new run. */
    pav_log("http", PAV_ERROR, 0, "error-repeat");
    text = read_log();
    TEST_ASSERT_EQUAL_INT(2, count_in(text, "error-repeat"));
    TEST_ASSERT_NOT_NULL(strstr(text, " ERROR http  previous line repeated 2 times"));
    TEST_ASSERT_EQUAL_INT(1, count_in(text, "previous line repeated"));
    TEST_ASSERT_TRUE(strstr(text, "repeated 2 times") < strstr(strstr(text, "error-repeat") + 1, "error-repeat"));
    free(text);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_log_repeats_flush_on_idle);
    return UNITY_END();
}
