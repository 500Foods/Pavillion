#include "harness.h"
#include "unity.h"


void test_message_get_load_redirect_from_fixture(void) {
    const char *http = getenv("PAV_FIXTURE_HTTP");
    char path[160];
    char got[192];
    char san[4096];
    char *cached = NULL;
    json_t *root;
    json_t *data;
    PavBytes page;
    int rowid;

    TEST_ASSERT_NOT_NULL_MESSAGE(http, "PAV_FIXTURE_HTTP must be set by make test");
    start_email_account("bhop", "?emails=1&redirect=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bhop' AND state='idle'", 1, "bhop",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bhop/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "hasRemote")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "remoteLoaded")));
    json_decref(root);

    rowid = scalar_int(path, "SELECT rowid FROM email WHERE id='e0'");
    TEST_ASSERT_TRUE(rowid > 0);
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bhop/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/moved.png"));
    TEST_ASSERT_NOT_NULL(strstr(cached, "data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"));
    free(cached);

    root = call_reply("message.get", "{\"id\":\"msg:bhop/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    json_decref(root);

    memset(&page, 0, sizeof(page));
    snprintf(san, sizeof(san), "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/%d\",\"method\":\"GET\"}", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(san, &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-blob://localhost/"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "data:image/png;base64,"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "/img/moved.png"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "/img/pixel.png"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    db_path_for_cfg(path, sizeof(path));
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bhop/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/moved.png"));
    TEST_ASSERT_NULL(strstr(cached, "data:image/png;base64,"));
    free(cached);
}

void test_message_get_load_https_hop_from_fixture(void) {
    char path[160];
    char got[192];
    char san[4096];
    char *cached = NULL;
    json_t *root;
    json_t *data;
    PavBytes page;
    int rowid;

    start_email_account("bhop2", "?emails=1&hop=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bhop2' AND state='idle'", 1, "bhop2",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bhop2/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "hasRemote")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "remoteLoaded")));
    json_decref(root);

    rowid = scalar_int(path, "SELECT rowid FROM email WHERE id='e0'");
    TEST_ASSERT_TRUE(rowid > 0);
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bhop2/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/hop.png"));
    TEST_ASSERT_NOT_NULL(strstr(cached, "data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"));
    free(cached);

    root = call_reply("message.get", "{\"id\":\"msg:bhop2/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    json_decref(root);

    memset(&page, 0, sizeof(page));
    snprintf(san, sizeof(san), "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/%d\",\"method\":\"GET\"}", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(san, &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-blob://localhost/"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "data:image/png;base64,"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "/img/hop.png"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "/img/pixel.png"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM remote_image"));
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bhop2/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/hop.png"));
    TEST_ASSERT_NULL(strstr(cached, "data:image/png;base64,"));
    free(cached);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_get_load_redirect_from_fixture);
    RUN_TEST(test_message_get_load_https_hop_from_fixture);
    return UNITY_END();
}
