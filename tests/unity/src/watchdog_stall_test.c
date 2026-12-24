#include "harness.h"
#include "unity.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif

static int64_t process_cpu_ms(void) {
#ifdef _WIN32
    FILETIME created;
    FILETIME exited;
    FILETIME kernel;
    FILETIME user;
    ULARGE_INTEGER k;
    ULARGE_INTEGER u;

    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        return -1;
    }
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return (int64_t)((k.QuadPart + u.QuadPart) / 10000);
#else
    struct rusage ru;

    if (getrusage(RUSAGE_SELF, &ru) != 0) {
        return -1;
    }
    return (int64_t)ru.ru_utime.tv_sec * 1000 + ru.ru_utime.tv_usec / 1000 +
           (int64_t)ru.ru_stime.tv_sec * 1000 + ru.ru_stime.tv_usec / 1000;
#endif
}


void test_watchdog_stall_records_silent_thread(void) {
    json_t *root;
    json_t *rows;
    struct timespec ts = {3, 0};
    int slot;
    int found = 0;
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_watchdog_test_limits(100, 1500);
    slot = pav_watchdog_register("probe");
    TEST_ASSERT_TRUE(slot >= 0);
    nanosleep(&ts, NULL);
    pav_log_flush();
    {
        struct timespec wait = {0, 200L * 1000000L};
        nanosleep(&wait, NULL);
    }
    root = call_reply("watchdog.list", "{\"limit\":20}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    rows = json_object_get(json_object_get(root, "data"), "rows");
    TEST_ASSERT_TRUE(json_is_array(rows));
    for (i = 0; i < json_array_size(rows); i++) {
        const char *name = json_string_value(json_object_get(json_array_get(rows, i), "name"));

        if (name != NULL && strcmp(name, "probe") == 0) {
            found = 1;
        }
    }
    TEST_ASSERT_TRUE(found);
    json_decref(root);
    pav_watchdog_unregister(slot);
    pav_watchdog_test_limits(0, 0);
    pavillion_stop();
}


void test_watchdog_tick_sleeps(void) {
    struct timespec wait = {1, 0};
    int64_t cpu0;
    int64_t cpu1;
    int64_t used;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    cpu0 = process_cpu_ms();
    TEST_ASSERT_TRUE(cpu0 >= 0);
    nanosleep(&wait, NULL);
    cpu1 = process_cpu_ms();
    TEST_ASSERT_TRUE(cpu1 >= cpu0);
    used = cpu1 - cpu0;
    /* A rejected 1 s timespec makes the watchdog spin and burn about 1 s of CPU. */
    TEST_ASSERT_TRUE_MESSAGE(used < 400, "watchdog tick did not sleep");
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_watchdog_stall_records_silent_thread);
    RUN_TEST(test_watchdog_tick_sleeps);
    return UNITY_END();
}
