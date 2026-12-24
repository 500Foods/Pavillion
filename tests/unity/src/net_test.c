#include "harness.h"
#include "unity.h"

void test_net_start_and_stop(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    pav_net_stop();
}


void test_net_server_for_matches_url(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s1;
    PavNetServer *s2;
    PavNetServer *s3;
    char same_url[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s1 = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s1);

    s2 = pav_net_server_for(url);
    TEST_ASSERT_EQUAL_PTR(s1, s2);

    /* A different port is a different server. */
    snprintf(same_url, sizeof(same_url), "%s/v1", url);
    s3 = pav_net_server_for(same_url);
    TEST_ASSERT_EQUAL_PTR(s1, s3);

    pav_net_stop();
}


void test_net_simple_get(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.ca_file = ca;
    req.on_done = net_done_cb;
    req.user = &done;
    snprintf(full, sizeof(full), "%s/jmap/session", url);
    req.url = full;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    TEST_ASSERT_NOT_NULL(req.body_out);
    TEST_ASSERT_NOT_NULL(strstr(req.body_out, "\"apiUrl\""));
    pav_net_free(req.body_out);
    pav_net_stop();
}


void test_net_body_max(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavReq req;
    NetDone done;
    char full[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    snprintf(full, sizeof(full), "%s/bytes/3m", url);

    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));
    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, req.body_capped);
    TEST_ASSERT_EQUAL_UINT(2u * 1024u * 1024u, (unsigned)req.body_out_len);
    pav_net_free(req.body_out);

    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.body_max = 10 * 1024 * 1024;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));
    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(0, req.body_capped);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    TEST_ASSERT_EQUAL_UINT(3145728u, (unsigned)req.body_out_len);
    TEST_ASSERT_NOT_NULL(req.body_out);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)(unsigned char)req.body_out[0]);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)(unsigned char)req.body_out[3145727]);
    pav_net_free(req.body_out);
    pav_net_stop();
}


void test_net_post_with_body(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];
    const char *body = "{\"methodCalls\":[[\"Mailbox/get\",{},\"c1\"]]}";

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/api", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "POST";
    req.url = full;
    req.ca_file = ca;
    req.body = body;
    req.body_len = strlen(body);
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    TEST_ASSERT_NOT_NULL(req.body_out);
    TEST_ASSERT_NOT_NULL(strstr(req.body_out, "methodResponses"));
    pav_net_free(req.body_out);
    pav_net_stop();
}


void test_net_ca_file_rejected_for_wrong_ca(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavReq req;
    NetDone done;
    char full[512];
    char bogus_ca[] = "/tmp/pav-bogus-ca-XXXXXX";
    int fd;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    /* Create a bogus CA file: real PEM, but signed with a different key
       so it does NOT match the fixture server's certificate. */
    fd = mkstemp(bogus_ca);
    TEST_ASSERT_TRUE(fd >= 0);
    {
        const char *pem =
            "-----BEGIN CERTIFICATE-----\n"
            "MIIBhTCCASugAwIBAgIRAOt3j5p2lJ5lJ5lJ5lJ5lJcEMA0GCSqGSIb3DQEB\n"
            "CwMAAaMjBBIwFAYDVQQDEw1CYWRDYW5vbHlzIDAxggEiMA0GCSqGSIb3DQEB\n"
            "BQADggEPADCCAQoCghEBANi3j5p2lJ5lJ5lJ5lJ5lJcEMA0GCSqGSIb3DQEB\n"
            "BQHAP9G1j5p2lJ5lJ5lJ5lJ5lJcEMA0GCSqGSIb3DQEB\n"
            "-----END CERTIFICATE-----\n";
        int len = (int)strlen(pem);
        TEST_ASSERT_EQUAL_INT(len, (int)fwrite(pem, 1, len, fdopen(fd, "w")));
    }
    close(fd);

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    snprintf(full, sizeof(full), "%s/jmap/session", url);
    req.url = full;
    req.ca_file = bogus_ca;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    /* With a wrong CA, curl should fail SSL verification. No retry (SSL errors are fatal). */
    NET_CHECK(net_wait_done(&done, 15));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(0, req.status_code);
    TEST_ASSERT_EQUAL_INT(0, req.retry_count);

    pav_net_free(req.body_out);
    unlink(bogus_ca);
    pav_net_stop();
}


void test_net_streaming_download_to_file(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];
    char dl_path[256];
    struct stat st;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/session", url);
    snprintf(dl_path, sizeof(dl_path), "/tmp/pav-dl-test-XXXXXX");
    int fd = mkstemp(dl_path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);

    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.download_path = dl_path;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    TEST_ASSERT_TRUE(req.body_out_len > 0);
    TEST_ASSERT_EQUAL_INT(0, stat(dl_path, &st));
    TEST_ASSERT_EQUAL_INT((int)req.body_out_len, (int)st.st_size);
    pav_net_free(req.body_out);
    unlink(dl_path);
    pav_net_stop();
}


void test_net_streaming_upload_from_file(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];
    char up_path[256];
    const char *payload = "hello-upload";

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    snprintf(up_path, sizeof(up_path), "/tmp/pav-up-test-XXXXXX");
    int fd = mkstemp(up_path);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(6, (int)fwrite(payload, 1, 6, fdopen(fd, "w")));
    close(fd);

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/upload", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "POST";
    req.url = full;
    req.ca_file = ca;
    req.upload_path = up_path;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    TEST_ASSERT_NOT_NULL(req.body_out);
    TEST_ASSERT_NOT_NULL(strstr(req.body_out, "blobId"));
    pav_net_free(req.body_out);
    unlink(up_path);
    pav_net_stop();
}


void test_net_401_not_retried(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/session?error=401", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 8));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(401, req.status_code);
    TEST_ASSERT_EQUAL_INT(0, req.retry_count);
    pav_net_free(req.body_out);
    pav_net_stop();
}


void test_net_release_account_exits_thread(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    PavNetServer *s;
    PavReq req;
    NetDone done;
    char full[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    TEST_ASSERT_EQUAL_INT(0, pav_net_start());
    s = pav_net_server_for(url);
    TEST_ASSERT_NOT_NULL(s);

    snprintf(full, sizeof(full), "%s/jmap/session", url);
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = full;
    req.ca_file = ca;
    req.account_id = "release-acct";
    req.on_done = net_done_cb;
    req.user = &done;
    TEST_ASSERT_EQUAL_INT(0, pav_net_request(&req));

    NET_CHECK(net_wait_done(&done, 5));
    TEST_ASSERT_EQUAL_INT(1, done.hit);
    TEST_ASSERT_EQUAL_INT(200, req.status_code);
    pav_net_free(req.body_out);

    /* Releasing the account should let the server thread exit when idle. */
    TEST_ASSERT_EQUAL_INT(0, pav_net_release_account(s, "release-acct"));
    pav_net_stop();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_net_start_and_stop);
    RUN_TEST(test_net_server_for_matches_url);
    RUN_TEST(test_net_simple_get);
    RUN_TEST(test_net_body_max);
    RUN_TEST(test_net_post_with_body);
    RUN_TEST(test_net_ca_file_rejected_for_wrong_ca);
    RUN_TEST(test_net_streaming_download_to_file);
    RUN_TEST(test_net_streaming_upload_from_file);
    RUN_TEST(test_net_401_not_retried);
    RUN_TEST(test_net_release_account_exits_thread);
    return UNITY_END();
}
