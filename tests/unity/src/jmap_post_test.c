#include "harness.h"
#include "unity.h"


void test_jmap_post_url_outlives_call(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavJmapCtx ctx;
    JmapWait w;
    char session[512];
    struct timespec ts;
    int done;
    int status;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    memset(&ctx, 0, sizeof(ctx));
    memset(&w, 0, sizeof(w));
    pthread_mutex_init(&w.mu, NULL);
    pthread_cond_init(&w.cv, NULL);
    snprintf(session, sizeof(session), "%s/jmap/session", url);
    ctx.session_url = session;
    ctx.request_json = strdup("{\"using\":[],\"methodCalls\":[]}");
    ctx.ca_file = ca;
    ctx.on_done = jmap_wait_done;
    ctx.user = &w;
    TEST_ASSERT_EQUAL_INT(0, pav_jmap_post(&ctx));
    /* The request must point at memory that outlives pav_jmap_post. */
    TEST_ASSERT_EQUAL_PTR(session, ctx.req.url);
    scribble_stack();
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 10;
    pthread_mutex_lock(&w.mu);
    while (!w.done && pthread_cond_timedwait(&w.cv, &w.mu, &ts) == 0) {
    }
    done = w.done;
    status = w.status;
    pthread_mutex_unlock(&w.mu);
    /* Stop before the asserts. A failure longjmps out, and a retry still
       in flight would call back into this stack frame. */
    pav_net_stop();
    pthread_mutex_destroy(&w.mu);
    pthread_cond_destroy(&w.cv);
    TEST_ASSERT_TRUE_MESSAGE(done, "jmap post did not finish");
    TEST_ASSERT_TRUE(status > 0);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_jmap_post_url_outlives_call);
    return UNITY_END();
}
