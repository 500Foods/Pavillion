#include "harness.h"
#include "unity.h"


void test_platform_fake_dirs_secrets_and_clock(void) {
    const PavPlatform *platform = pav_platform();
    char data[256];
    char runtime[256];
    char stamp[32];
    char err[256];
    char *secret = NULL;
    struct stat st;
    void *thread = NULL;
    int flag = 0;
    PavillionStatus status;

    TEST_ASSERT_EQUAL_INT(0, platform->dir(PAV_DIR_DATA, data, sizeof(data)));
    TEST_ASSERT_EQUAL_INT(0, stat(data, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    ASSERT_MODE(0700, st);
    TEST_ASSERT_EQUAL_INT(0, platform->dir(PAV_DIR_RUNTIME, runtime, sizeof(runtime)));
    TEST_ASSERT_TRUE(strcmp(data, runtime) != 0);
    TEST_ASSERT_EQUAL_INT(0, stat(runtime, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    platform->on_network_change(NULL, NULL);
    platform->on_resume(NULL, NULL);

    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING, platform->secret_get("pavillion", "default/a", &secret));
    TEST_ASSERT_NULL(secret);
    TEST_ASSERT_EQUAL_INT(0,
                          platform->secret_set("pavillion", "default/a", "Account", "s3cret"));
    TEST_ASSERT_EQUAL_INT(0, platform->secret_get("pavillion", "default/a", &secret));
    TEST_ASSERT_EQUAL_STRING("s3cret", secret);
    free(secret);
    secret = NULL;
    TEST_ASSERT_EQUAL_INT(0, platform->secret_delete("pavillion", "default/a"));
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING, platform->secret_get("pavillion", "default/a", &secret));

    pav_platform_fake_set_now_ms(1700000000123LL);
    TEST_ASSERT_TRUE(platform->now_ms() == 1700000000123LL);
    TEST_ASSERT_EQUAL_INT(0, pav_format_utc(stamp, sizeof(stamp), platform->now_ms()));
    TEST_ASSERT_EQUAL_STRING("2023-11-14T22:13:20.123Z", stamp);

    TEST_ASSERT_EQUAL_INT(0, pav_thread_create(&thread, platform_thread_fn, &flag));
    TEST_ASSERT_EQUAL_INT(0, pav_thread_join(thread));
    TEST_ASSERT_EQUAL_INT(1, flag);

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pavillion_status(&status));
    TEST_ASSERT_EQUAL_STRING("ready", status.state);
    TEST_ASSERT_EQUAL_STRING("fake", pav_platform()->name);
}


/* API.md Conventions: absolute paths per platform. */
void test_path_is_absolute_per_platform(void) {
    char parent[64];

    TEST_ASSERT_TRUE(pav_path_is_absolute("/tmp/a.pem"));
    TEST_ASSERT_FALSE(pav_path_is_absolute("rel/a.pem"));
    TEST_ASSERT_FALSE(pav_path_is_absolute(""));
    TEST_ASSERT_FALSE(pav_path_is_absolute(NULL));
#ifdef _WIN32
    TEST_ASSERT_TRUE(pav_path_is_absolute("C:/a/ca.pem"));
    TEST_ASSERT_TRUE(pav_path_is_absolute("d:\\a\\ca.pem"));
    TEST_ASSERT_TRUE(pav_path_is_absolute("\\\\host\\share\\ca.pem"));
    TEST_ASSERT_FALSE(pav_path_is_absolute("C:ca.pem"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_parent(parent, sizeof(parent), "D:\\a\\b.csv"));
    TEST_ASSERT_EQUAL_STRING("D:\\a", parent);
    TEST_ASSERT_EQUAL_INT(0, pav_path_parent(parent, sizeof(parent), "D:/b.csv"));
    TEST_ASSERT_EQUAL_STRING("D:/", parent);
#else
    TEST_ASSERT_FALSE(pav_path_is_absolute("C:/a/ca.pem"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_parent(parent, sizeof(parent), "/a/b.csv"));
    TEST_ASSERT_EQUAL_STRING("/a", parent);
#endif
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_platform_fake_dirs_secrets_and_clock);
    RUN_TEST(test_path_is_absolute_per_platform);
    return UNITY_END();
}
