#include "harness.h"
#include "unity.h"


#ifndef _WIN32

void test_profile_lock_refuses_second_attach(void) {
    PavillionStatus status;
    int fd;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pavillion_stop();
    /* Another process holds the profile: flock is per open file, so this
       descriptor stands in for it. */
    fd = lock_profile_fd();
    TEST_ASSERT_EQUAL_INT(0, flock(fd, LOCK_EX | LOCK_NB));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pavillion_status(&status));
    TEST_ASSERT_EQUAL_STRING("error", status.state);
    TEST_ASSERT_EQUAL_STRING("This profile is open in another Pavillion window.", status.error);
    pavillion_stop();
    close(fd);
}

void test_profile_lock_held_while_attached_and_released_at_stop(void) {
    PavillionStatus status;
    int fd;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pavillion_status(&status));
    TEST_ASSERT_EQUAL_STRING("ready", status.state);
    fd = lock_profile_fd();
    TEST_ASSERT_EQUAL_INT(-1, flock(fd, LOCK_EX | LOCK_NB));
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, flock(fd, LOCK_EX | LOCK_NB));
    TEST_ASSERT_EQUAL_INT(0, flock(fd, LOCK_UN));
    close(fd);
    /* A fresh start takes it again. */
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pavillion_status(&status));
    TEST_ASSERT_EQUAL_STRING("ready", status.state);
}
#else
void test_profile_lock_refuses_second_attach(void) {
    TEST_IGNORE_MESSAGE("flock test is POSIX; Windows uses LockFileEx");
}

void test_profile_lock_held_while_attached_and_released_at_stop(void) {
    TEST_IGNORE_MESSAGE("flock test is POSIX; Windows uses LockFileEx");
}
#endif


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_profile_lock_refuses_second_attach);
    RUN_TEST(test_profile_lock_held_while_attached_and_released_at_stop);
    return UNITY_END();
}
