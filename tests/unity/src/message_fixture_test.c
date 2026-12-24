#include "harness.h"
#include "unity.h"


void test_message_get_from_fixture(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;

    start_email_account("bget", "?emails=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bget' AND state='idle'", 1, "bget",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bget/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "text")), "Hello e0"));
    TEST_ASSERT_EQUAL_STRING("list.example", json_string_value(json_object_get(data, "listId")));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT store_version FROM body_cache"));
    TEST_ASSERT_EQUAL_STRING("example.com; dkim=pass",
                             json_string_value(json_object_get(data, "authenticationResults")));
    TEST_ASSERT_NULL(json_object_get(data, "htmlSanitized"));
    {
        const char *html_url = json_string_value(json_object_get(data, "htmlUrl"));
        PavBytes page;
        char req[320];

        TEST_ASSERT_NOT_NULL(html_url);
        TEST_ASSERT_EQUAL_INT(0, strncmp(html_url, "pav-html://mail/", 16));
        TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "links")));
        TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "hasRemote")));
        snprintf(req, sizeof(req), "{\"scheme\":\"pav-html\",\"url\":\"%s\",\"method\":\"GET\"}", html_url);
        memset(&page, 0, sizeof(page));
        TEST_ASSERT_EQUAL_INT(0, pav_protocol(req, &page));
        TEST_ASSERT_EQUAL_INT(200, page.status);
        TEST_ASSERT_NOT_NULL(page.body);
        TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Hello e0"));
        TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "default-src 'none'"));
        pavillion_free(page.headers_json);
        pavillion_free(page.body);
    }
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_get_from_fixture);
    return UNITY_END();
}
