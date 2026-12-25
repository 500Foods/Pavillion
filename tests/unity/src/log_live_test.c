#include "harness.h"
#include "unity.h"

#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>


static pthread_mutex_t g_live_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_live_cv = PTHREAD_COND_INITIALIZER;
static int g_live_hits;
static char g_live_json[4096];


static void live_cb(const char *name, const char *json, void *user) {
    (void)user;
    if (name == NULL || strcmp(name, "log.lines") != 0 || json == NULL) {
        return;
    }
    pthread_mutex_lock(&g_live_mu);
    g_live_hits += 1;
    snprintf(g_live_json, sizeof(g_live_json), "%s", json);
    pthread_cond_signal(&g_live_cv);
    pthread_mutex_unlock(&g_live_mu);
}


static int wait_live_text(const char *fragment, int timeout_ms) {
    struct timespec deadline;
    int hit = 0;

    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += (long)timeout_ms * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += deadline.tv_nsec / 1000000000L;
        deadline.tv_nsec %= 1000000000L;
    }
    pthread_mutex_lock(&g_live_mu);
    while (strstr(g_live_json, fragment) == NULL) {
        if (pthread_cond_timedwait(&g_live_cv, &g_live_mu, &deadline) != 0) {
            break;
        }
    }
    hit = strstr(g_live_json, fragment) != NULL;
    pthread_mutex_unlock(&g_live_mu);
    return hit;
}


void test_log_live_off_skips_event(void) {
    json_t *root;
    json_t *lines;
    int hits_off;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_on_event(live_cb, NULL);

    root = call_reply("log.live", "{}");
    assert_call_error(root, "bad_args", "log.live requires on");
    json_decref(root);
    root = call_reply("log.live", "{\"on\":1}");
    assert_call_error(root, "bad_args", "on must be a boolean");
    json_decref(root);

    root = call_reply("log.live", "{\"on\":false}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);

    pav_log_flush();
    usleep(150000);
    pthread_mutex_lock(&g_live_mu);
    g_live_hits = 0;
    g_live_json[0] = '\0';
    pthread_mutex_unlock(&g_live_mu);

    pav_log("core", PAV_INFO, 0, "live-off-line");
    pav_log_flush();
    usleep(200000);
    pthread_mutex_lock(&g_live_mu);
    hits_off = g_live_hits;
    pthread_mutex_unlock(&g_live_mu);
    TEST_ASSERT_EQUAL_INT(0, hits_off);

    root = call_reply("log.tail", "{}");
    lines = tail_lines(root);
    TEST_ASSERT_TRUE(lines_have(lines, "live-off-line"));
    json_decref(root);

    root = call_reply("log.live", "{\"on\":true}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);

    pav_log("core", PAV_INFO, 0, "live-on-line");
    pav_log_flush();
    TEST_ASSERT_TRUE(wait_live_text("live-on-line", 1000));

    pav_on_event(NULL, NULL);
    pavillion_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_log_live_off_skips_event);
    return UNITY_END();
}
