#include "harness.h"
#include "unity.h"


void test_api_version_matches_header(void) {
    int version = pavillion_api_version();

    TEST_ASSERT_EQUAL_INT(PAVILLION_API_VERSION, version);
    TEST_ASSERT_TRUE(version >= 1);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_api_version_matches_header);
    return UNITY_END();
}
