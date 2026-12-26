#include "harness.h"
#include "unity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const unsigned char k_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
    0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xfc, 0xcf, 0xc0, 0x50,
    0x0f, 0x00, 0x04, 0x85, 0x01, 0x80, 0x84, 0xa9, 0x8c, 0x21, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
    0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

static int fake_fetch(const char *url, int timeout_ms, unsigned char **out, size_t *out_n, char *mime, size_t mime_n) {
    unsigned char *copy;

    (void)timeout_ms;
    if (url == NULL || out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    copy = malloc(sizeof(k_png));
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, k_png, sizeof(k_png));
    *out = copy;
    *out_n = sizeof(k_png);
    if (mime != NULL && mime_n > 0) {
        snprintf(mime, mime_n, "image/png");
    }
    return 0;
}

static int listed_remote(json_t *data) {
    json_t *parts = json_object_get(data, "attachments");
    size_t i;

    if (!json_is_array(parts)) {
        return 0;
    }
    for (i = 0; i < json_array_size(parts); i++) {
        const char *id = json_string_value(json_object_get(json_array_get(parts, i), "partId"));

        if (id != NULL && strcmp(id, "remote:1") == 0) {
            return 1;
        }
    }
    return 0;
}

void test_message_get_challenge_stays_blank_without_browser(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;

    pav_browser_fetch_set(NULL);
    start_email_account("bchal", "?emails=1&challenge=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bchal' AND state='idle'", 1, "bchal",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bchal/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "hasRemote")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "remoteLoaded")));
    TEST_ASSERT_FALSE(listed_remote(data));
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM remote_image"));
}

static int g_flaky_tries;

static int flaky_fetch(const char *url, int timeout_ms, unsigned char **out, size_t *out_n, char *mime, size_t mime_n) {
    g_flaky_tries++;
    if (g_flaky_tries < 3) {
        if (out != NULL) {
            *out = NULL;
        }
        if (out_n != NULL) {
            *out_n = 0;
        }
        return 1;
    }
    return fake_fetch(url, timeout_ms, out, out_n, mime, mime_n);
}

static int g_fail_tries;

static int fail_fetch(const char *url, int timeout_ms, unsigned char **out, size_t *out_n, char *mime, size_t mime_n) {
    (void)url;
    (void)timeout_ms;
    (void)mime;
    (void)mime_n;
    g_fail_tries++;
    if (out != NULL) {
        *out = NULL;
    }
    if (out_n != NULL) {
        *out_n = 0;
    }
    return 1;
}

void test_message_get_challenge_retries_twice_then_loads(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;

    g_flaky_tries = 0;
    pav_browser_fetch_set(flaky_fetch);
    start_email_account("bretry", "?emails=1&challenge=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bretry' AND state='idle'", 1, "bretry",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bretry/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, g_flaky_tries);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    TEST_ASSERT_TRUE(listed_remote(data));
    json_decref(root);
    pav_browser_fetch_set(NULL);
}

void test_message_get_challenge_stops_after_three_misses(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;

    g_fail_tries = 0;
    pav_browser_fetch_set(fail_fetch);
    start_email_account("bmiss", "?emails=1&challenge=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bmiss' AND state='idle'", 1, "bmiss",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bmiss/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, g_fail_tries);
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "remoteLoaded")));
    TEST_ASSERT_FALSE(listed_remote(data));
    json_decref(root);
    pav_browser_fetch_set(NULL);
}

void test_message_get_challenge_uses_browser_fetch(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;

    pav_browser_fetch_set(fake_fetch);
    start_email_account("bpass", "?emails=1&challenge=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bpass' AND state='idle'", 1, "bpass",
                      got, sizeof(got)),
        got);
    root = call_reply("message.get", "{\"id\":\"msg:bpass/a1:e0\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "remoteLoaded")));
    TEST_ASSERT_TRUE(listed_remote(data));
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM remote_image"));
    pav_browser_fetch_set(NULL);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_get_challenge_stays_blank_without_browser);
    RUN_TEST(test_message_get_challenge_uses_browser_fetch);
    RUN_TEST(test_message_get_challenge_retries_twice_then_loads);
    RUN_TEST(test_message_get_challenge_stops_after_three_misses);
    return UNITY_END();
}
