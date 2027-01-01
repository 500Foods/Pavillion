#include "harness.h"
#include "unity.h"

#include <string.h>


void test_message_get_load_from_fixture(void) {
    char path[160];
    char got[192];
    char san[4096];
    char *cached = NULL;
    json_t *root;
    json_t *data;
    PavBytes page;
    int rowid;

    start_email_account("bload", "?emails=1&remote=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bload' AND state='idle'", 1, "bload",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bload/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "hasRemote")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "remoteLoaded")));
    json_decref(root);

    rowid = scalar_int(path, "SELECT rowid FROM email WHERE id='e0'");
    TEST_ASSERT_TRUE(rowid > 0);
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bload/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/pixel.png"));
    TEST_ASSERT_NOT_NULL(strstr(cached, "data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"));
    free(cached);

    root = call_reply("message.get", "{\"id\":\"msg:bload/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "htmlBytes")) > 0);
    {
        json_t *parts = json_object_get(data, "attachments");
        json_t *one;
        size_t i;
        int saw = 0;

        TEST_ASSERT_TRUE(json_is_array(parts));
        for (i = 0; i < json_array_size(parts); i++) {
            one = json_array_get(parts, i);
            if (strcmp(json_string_value(json_object_get(one, "partId")), "remote:1") == 0) {
                saw = 1;
                TEST_ASSERT_EQUAL_STRING("inline", json_string_value(json_object_get(one, "disposition")));
                TEST_ASSERT_EQUAL_STRING("pixel.png", json_string_value(json_object_get(one, "name")));
            }
        }
        TEST_ASSERT_TRUE(saw);
    }
    json_decref(root);

    memset(&page, 0, sizeof(page));
    snprintf(san, sizeof(san), "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/%d\",\"method\":\"GET\"}", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(san, &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-blob://localhost/"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "data:image/png;base64,"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "/img/pixel.png"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    db_path_for_cfg(path, sizeof(path));
    snprintf(san, sizeof(san), "body-san:%d", rowid);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("bload/a1", san, path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "/img/pixel.png"));
    TEST_ASSERT_NULL(strstr(cached, "data:image/png;base64,"));
    free(cached);

    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM remote_image"));

    root = call_reply("message.get", "{\"id\":\"msg:bload/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    {
        json_t *parts = json_object_get(data, "attachments");
        json_t *one;
        size_t i;

        TEST_ASSERT_TRUE(json_is_array(parts));
        for (i = 0; i < json_array_size(parts); i++) {
            one = json_array_get(parts, i);
            TEST_ASSERT_TRUE(strncmp(json_string_value(json_object_get(one, "partId")), "remote:", 7) != 0);
        }
    }
    json_decref(root);

    root = call_reply("message.get", "{\"id\":\"msg:bload/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    {
        json_t *parts = json_object_get(data, "attachments");
        json_t *one;
        size_t i;
        int saw = 0;

        for (i = 0; i < json_array_size(parts); i++) {
            one = json_array_get(parts, i);
            if (strcmp(json_string_value(json_object_get(one, "partId")), "remote:1") == 0) {
                saw = 1;
            }
        }
        TEST_ASSERT_TRUE(saw);
    }
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_get_load_from_fixture);
    return UNITY_END();
}
