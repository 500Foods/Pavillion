#include "harness.h"
#include "unity.h"


void test_body_email_get_request(void) {
    char *text = pav_body_email_get_request("a1", "e0");
    json_error_t jerr;
    json_t *root;
    json_t *call;
    json_t *args;
    json_t *props;
    int saw_list = 0;
    size_t i;

    TEST_ASSERT_NOT_NULL(text);
    root = json_loads(text, 0, &jerr);
    free(text);
    TEST_ASSERT_NOT_NULL(root);
    call = json_array_get(json_object_get(root, "methodCalls"), 0);
    TEST_ASSERT_EQUAL_STRING("Email/get", json_string_value(json_array_get(call, 0)));
    args = json_array_get(call, 1);
    TEST_ASSERT_EQUAL_STRING("a1", json_string_value(json_object_get(args, "accountId")));
    TEST_ASSERT_EQUAL_INT(2097152, (int)json_integer_value(json_object_get(args, "maxBodyValueBytes")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(args, "fetchTextBodyValues")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(args, "fetchHTMLBodyValues")));
    props = json_object_get(args, "properties");
    for (i = 0; i < json_array_size(props); i++) {
        const char *name = json_string_value(json_array_get(props, i));

        if (name != NULL && strcmp(name, "header:List-Id:asText") == 0) {
            saw_list = 1;
        }
    }
    TEST_ASSERT_TRUE(saw_list);
    json_decref(root);
    TEST_ASSERT_NULL(pav_body_email_get_request("", "e0"));
}


void test_body_after_email_get_skips_download(void) {
    /* 0 stored, 1 download, -1 stop. Status 0 must not download. */
    TEST_ASSERT_EQUAL_INT(0, pav_body_after_email_get(200, 1, 0, 0));
    TEST_ASSERT_EQUAL_INT(1, pav_body_after_email_get(200, 1, 0, 1));
    TEST_ASSERT_EQUAL_INT(-1, pav_body_after_email_get(200, 1, 0, -1));
    TEST_ASSERT_EQUAL_INT(-1, pav_body_after_email_get(200, 0, 1, 0));
    TEST_ASSERT_EQUAL_INT(-1, pav_body_after_email_get(0, 0, 0, 0));
    TEST_ASSERT_EQUAL_INT(-1, pav_body_after_email_get(404, 0, 0, 0));
    TEST_ASSERT_EQUAL_INT(-1, pav_body_after_email_get(503, 0, 0, 0));
    TEST_ASSERT_EQUAL_INT(1, pav_body_after_email_get(200, 0, 0, 0));
}


void test_message_get_cached(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Hello\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "List-Id: <list.example>\r\n"
        "Authentication-Results: example.com; dkim=pass\r\n"
        "\r\n"
        "Hello plain\r\n";
    json_t *root;
    json_t *data;
    json_t *from;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("msg:foods/a1:e1", json_string_value(json_object_get(data, "id")));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "text")), "Hello plain"));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "listId")), "list.example"));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "authenticationResults")), "dkim=pass"));
    TEST_ASSERT_NULL(json_object_get(data, "htmlSanitized"));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "htmlUrl")));
    TEST_ASSERT_EQUAL_STRING("pav-html://header/1", json_string_value(json_object_get(data, "headerUrl")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "sourceUrl")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "links")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "hasRemote")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "isDraft")));
    TEST_ASSERT_EQUAL_INT64(1700000000000LL, json_integer_value(json_object_get(data, "date")));
    TEST_ASSERT_EQUAL_STRING("idn1", json_string_value(json_object_get(data, "identityHint")));
    from = json_object_get(data, "from");
    TEST_ASSERT_EQUAL_STRING("Ann", json_string_value(json_object_get(json_array_get(from, 0), "name")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "attachments")));
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "wordCount")) >= 2);
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "readingGrade")));
    TEST_ASSERT_TRUE(json_is_integer(json_object_get(data, "size")));
    json_decref(root);

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e:2\"}");
    assert_call_error(root, "not_ready", "session");
    json_decref(root);
}


void test_text_stats(void) {
    int words = 0;
    int grade = 0;
    char sample[512];
    int i;

    TEST_ASSERT_EQUAL_INT(0, pav_text_stats("Hello there.", &words, &grade));
    TEST_ASSERT_EQUAL_INT(2, words);
    TEST_ASSERT_EQUAL_INT(-1, grade);

    sample[0] = '\0';
    for (i = 0; i < 8; i++) {
        TEST_ASSERT_TRUE(strlen(sample) + 48 < sizeof(sample));
        strcat(sample, "The cat sat on the mat and looked at the dog. ");
    }
    TEST_ASSERT_EQUAL_INT(0, pav_text_stats(sample, &words, &grade));
    TEST_ASSERT_TRUE(words > 20);
    TEST_ASSERT_TRUE(grade > 0);
}


void test_message_get_body_stats(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Hello\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "\r\n"
        "Hello plain\r\n";
    json_t *root;
    json_t *data;
    char path[160];
    int words;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    words = (int)json_integer_value(json_object_get(data, "wordCount"));
    TEST_ASSERT_TRUE(words >= 2);
    json_decref(root);

    snprintf(path, sizeof(path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(words, scalar_int(path, "SELECT word_count FROM body_cache WHERE email_rowid=1"));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)"UPDATE body_cache SET word_count=NULL, reading_grade=NULL WHERE email_rowid=1"),
                                  g_sql_err);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM body_cache WHERE email_rowid=1 AND word_count IS NULL"));

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(words, (int)json_integer_value(json_object_get(data, "wordCount")));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(words, scalar_int(path, "SELECT word_count FROM body_cache WHERE email_rowid=1"));
    pavillion_stop();
}


void test_message_get_html_pane(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Html\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: multipart/alternative; boundary=bnd\r\n"
        "\r\n"
        "--bnd\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "\r\n"
        "Plain hello\r\n"
        "--bnd\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "\r\n"
        "<p>Visible hello</p><a href=\"https://example.test/a\">Go</a>"
        "<img src=\"https://images.example.test/x.png\"><script>SCRIPTSECRET</script>\r\n"
        "--bnd--\r\n";
    json_t *root;
    json_t *data;
    json_t *links;
    char *reply = NULL;
    char *cached = NULL;
    char path[4096];
    PavBytes page;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/0\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    /* true would fetch the remote image. This check stays on the blocked file. */
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("pav-html://mail/1", json_string_value(json_object_get(data, "htmlUrl")));
    TEST_ASSERT_EQUAL_STRING("pav-html://header/1", json_string_value(json_object_get(data, "headerUrl")));
    TEST_ASSERT_EQUAL_STRING("pav-html://source/1", json_string_value(json_object_get(data, "sourceUrl")));
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "htmlBytes")) > 0);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "hasRemote")));
    TEST_ASSERT_NULL(json_object_get(data, "htmlSanitized"));
    links = json_object_get(data, "links");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(links));
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", json_string_value(json_array_get(links, 0)));
    TEST_ASSERT_EQUAL_STRING("Go", json_string_value(json_array_get(json_object_get(data, "linkText"), 0)));
    reply = json_dumps(data, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL(reply);
    TEST_ASSERT_NULL(strstr(reply, "SCRIPTSECRET"));
    TEST_ASSERT_NULL(strstr(reply, "images.example.test"));
    TEST_ASSERT_NULL(strstr(reply, "<script"));
    free(reply);
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-san:1", path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NOT_NULL(strstr(cached, "pav-link://pav-sentinel/"));
    TEST_ASSERT_NULL(strstr(cached, "pav-link://mail/"));
    TEST_ASSERT_NULL(strstr(cached, "SCRIPTSECRET"));
    free(cached);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Visible hello"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-link://mail/0"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "pav-sentinel"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "SCRIPTSECRET"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "images.example.test"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "default-src 'none'"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "frame-src pav-link:"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "Access-Control-Allow-Origin"));
    TEST_ASSERT_NULL(strstr(page.headers_json, "script-src"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "scrollIntoView"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "<script"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://header/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Subject: Html"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "["));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "text/plain"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "Access-Control-Allow-Origin"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "<script"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://source/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Visible hello"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "SCRIPTSECRET"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "text/plain"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                                 "{\"scheme\":\"pav-html\",\"url\":\"pav-html://header/1?s=0123456789abcdef0123456789abcdef\","
                                 "\"method\":\"GET\"}",
                                 &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1?s=zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\","
                              "\"method\":\"GET\"}",
                              &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1?s=0123456789abcdef0123456789abcdef\","
                              "\"method\":\"GET\"}",
                              &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Visible hello"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "nonce=\"0123456789abcdef0123456789abcdef\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "scrollIntoView"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "kind:\"ready\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "kind:\"hover\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "data.kind!==\"view\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "paintBars"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "document.documentElement.style.overflow"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "html.style.overflow"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "body.style.zoom"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "DOMContentLoaded"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "addEventListener(\"load\",ready)"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "14*num(view.scrollbars,1)/z"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "script-src 'nonce-0123456789abcdef0123456789abcdef'"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "script-src 'nonce-0123456789abcdef0123456789abcdef'"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "data-pav-tip"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "tipOf"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "leftAlign"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "pav-fit-seal"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "kind:\"size\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Vanadium Sans"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "insetSides"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "topGap"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "edgeGaps"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "min=5"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "layoutNeeded"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-msg-theme"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "applyTheme"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "window.print"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "CanvasText"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "SCRIPTSECRET"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    pav_platform_fake_reset();
    root = call_reply("link.open", "{\"url\":\"https://example.test/a\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", pav_platform_fake_opened_url());
    json_decref(root);
    root = call_reply("link.open", "{\"url\":\"javascript:alert(1)\"}");
    assert_call_error(root, "bad_args", "http");
    json_decref(root);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", pav_platform_fake_opened_url());
    root = call_reply("link.open", "{\"url\":\"mailto:a@b.test\"}");
    assert_call_error(root, "bad_args", "http");
    json_decref(root);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", pav_platform_fake_opened_url());
    root = call_reply("link.open", "{\"url\":\"https://user@example.test/a\"}");
    assert_call_error(root, "bad_args", "http");
    json_decref(root);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", pav_platform_fake_opened_url());
}


void test_message_print(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Html\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: multipart/alternative; boundary=bnd\r\n"
        "\r\n"
        "--bnd\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "\r\n"
        "Plain hello\r\n"
        "--bnd\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "\r\n"
        "<p>Visible hello</p>\r\n"
        "--bnd--\r\n";
    json_t *root;
    json_t *data;
    PavBytes page;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://print/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":false}");
    assert_ok(root);
    json_decref(root);

    root = call_reply("message.print", "{\"id\":\"msg:foods/a1:e1\",\"tab\":\"plain\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("pav-html://print/1", json_string_value(json_object_get(data, "url")));
    json_decref(root);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://print/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(page.body);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Plain hello"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "background:#fff"));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "color:#000"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "<script"));
    TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "text/html"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "Visible hello"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1?s=0123456789abcdef0123456789abcdef&print=1\","
                              "\"method\":\"GET\"}",
                              &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "fg:\"#000000\",bg:\"#ffffff\""));
    TEST_ASSERT_NULL(strstr((char *)page.body, "fg:\"#ffffff\",bg:\"#000000\""));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1?s=0123456789abcdef0123456789abcdef\","
                              "\"method\":\"GET\"}",
                              &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "fg:\"#ffffff\",bg:\"#000000\""));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1?print=1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0,
                          pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://print/1?s=0123456789abcdef0123456789abcdef\","
                                       "\"method\":\"GET\"}",
                                       &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    root = call_reply("message.print", "{\"id\":\"msg:foods/a1:e1\",\"tab\":\"source\"}");
    assert_ok(root);
    json_decref(root);
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://print/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "&lt;p&gt;Visible hello&lt;/p&gt;"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    root = call_reply("message.print", "{\"id\":\"msg:foods/a1:e1\",\"tab\":\"message\"}");
    assert_call_error(root, "bad_args", "tab");
    json_decref(root);
    root = call_reply("message.print", "{\"id\":\"e1\",\"tab\":\"plain\"}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    root = call_reply("message.print", "{\"id\":\"msg:foods/a1:missing\",\"tab\":\"plain\"}");
    assert_call_error(root, "not_found", "unknown");
    json_decref(root);

    pavillion_stop();
}


void test_print_pdf_path(void) {
    char path[4096];
    char again[4096];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_print_pdf_path(path, sizeof(path)));
    TEST_ASSERT_NOT_NULL(strstr(path, "print-"));
    TEST_ASSERT_NOT_NULL(strstr(path, ".pdf"));
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    TEST_ASSERT_EQUAL_INT(0, pav_open_path(path));
    TEST_ASSERT_NOT_NULL(strstr(pav_platform_fake_opened_url(), "file://"));
    TEST_ASSERT_NOT_NULL(strstr(pav_platform_fake_opened_url(), ".pdf"));
    TEST_ASSERT_EQUAL_INT(0, pav_print_pdf_path(again, sizeof(again)));
    TEST_ASSERT_TRUE(strcmp(path, again) != 0);
    TEST_ASSERT_EQUAL_INT(-1, pav_open_path("print.pdf"));
    TEST_ASSERT_EQUAL_INT(-1, pav_open_path(NULL));
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(-1, stat(path, &st));
}


void test_message_get_cid_pane(void) {
    char *raw = slurp("tests/corpus/cid-signature.eml");
    json_t *root;
    json_t *data;
    char *cached = NULL;
    char path[4096];
    PavBytes page;
    PavBytes image;
    unsigned char *bytes = NULL;
    size_t n = 0;
    char mime[64];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", raw, strlen(raw)));
    free(raw);

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("pav-html://mail/1", json_string_value(json_object_get(data, "htmlUrl")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(data, "attachments")));
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-san:1", path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NOT_NULL(strstr(cached, "pav-cid://1/logo%40pavillion.test"));
    TEST_ASSERT_NULL(strstr(cached, "cid:logo@pavillion.test"));
    free(cached);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "pav-cid://1/logo%40pavillion.test"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    TEST_ASSERT_EQUAL_INT(0, pav_cid_read(1, "logo@pavillion.test", &bytes, &n, mime, sizeof(mime)));
    TEST_ASSERT_TRUE(n > 8);
    TEST_ASSERT_EQUAL_UINT8(0x89, bytes[0]);
    TEST_ASSERT_EQUAL_STRING("image/png", mime);
    free(bytes);

    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-cid\",\"url\":\"pav-cid://1/logo%40pavillion.test\",\"method\":\"GET\"}",
                              &image));
    TEST_ASSERT_EQUAL_INT(200, image.status);
    TEST_ASSERT_TRUE(image.body_len > 8);
    TEST_ASSERT_EQUAL_UINT8(0x89, ((unsigned char *)image.body)[0]);
    TEST_ASSERT_NOT_NULL(strstr(image.headers_json, "image/png"));
    pavillion_free(image.headers_json);
    pavillion_free(image.body);

    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-cid\",\"url\":\"pav-cid://1/other%40pavillion.test\",\"method\":\"GET\"}",
                              &image));
    TEST_ASSERT_EQUAL_INT(404, image.status);
    pavillion_free(image.headers_json);
    pavillion_free(image.body);

    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                              "{\"scheme\":\"pav-cid\",\"url\":\"pav-cid://2/logo%40pavillion.test\",\"method\":\"GET\"}",
                              &image));
    TEST_ASSERT_EQUAL_INT(404, image.status);
    pavillion_free(image.headers_json);
    pavillion_free(image.body);

    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://a/b\",\"method\":\"GET\"}",
                                          &image));
    TEST_ASSERT_EQUAL_INT(404, image.status);
    pavillion_free(image.headers_json);
    pavillion_free(image.body);

    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-skel:1", path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NOT_NULL(strstr(cached, "logo@pavillion.test"));
    free(cached);
}


void test_message_get_args(void) {
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    root = call_reply("message.get", "{\"id\":\"e1\"}");
    assert_call_error(root, "bad_args", NULL);
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"\"}");
    assert_call_error(root, "bad_args", NULL);
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":1}");
    assert_call_error(root, "bad_args", "allowRemote");
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"trusted\":1}");
    assert_call_error(root, "bad_args", "trusted");
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"headers\":1}");
    assert_call_error(root, "bad_args", "headers");
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"extra\":true}");
    assert_call_error(root, "bad_args", "extra");
    json_decref(root);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:missing\"}");
    assert_call_error(root, "not_found", NULL);
    json_decref(root);
}


void test_message_get_trusted(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Toggle\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "\r\n"
        "<label for=\"ccc-toc-toggle\">?</label>"
        "<input type=\"checkbox\" id=\"ccc-toc-toggle\" style=\"display:none\">"
        "<div>TOCINFO</div><script>SCRIPTSECRET</script>\r\n";
    json_t *root;
    char *cached = NULL;
    char path[4096];
    PavBytes page;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":false}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-san:1", path, sizeof(path)));
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "<input"));
    TEST_ASSERT_NULL(strstr(cached, "for="));
    free(cached);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NULL(strstr((char *)page.body, "<input"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"trusted\":true}");
    assert_ok(root);
    json_decref(root);
    cached = slurp(path);
    TEST_ASSERT_NOT_NULL(cached);
    TEST_ASSERT_NULL(strstr(cached, "<input"));
    free(cached);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "type=\"checkbox\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "id=\"m-ccc-toc-toggle\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "for=\"m-ccc-toc-toggle\""));
    TEST_ASSERT_NULL(strstr((char *)page.body, "SCRIPTSECRET"));
    TEST_ASSERT_NULL(strstr((char *)page.body, "<script"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\",\"allowRemote\":false}");
    assert_ok(root);
    json_decref(root);
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/1\",\"method\":\"GET\"}",
                                          &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_NULL(strstr((char *)page.body, "<input"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);
}


void test_body_apply_jmap(void) {
    static const char trunc[] =
        "{\"header:List-Id:asText\":\"list.example\","
        "\"header:Authentication-Results:asText\":\"example.com; dkim=pass\","
        "\"textBody\":[{\"partId\":\"1\",\"type\":\"text/plain\"}],"
        "\"htmlBody\":[{\"partId\":\"2\",\"type\":\"text/html\"}],"
        "\"bodyValues\":{\"1\":{\"value\":\"Hello\",\"isTruncated\":true,\"isEncodingProblem\":false}},"
        "\"bodyStructure\":{\"partId\":\"0\",\"type\":\"multipart/alternative\",\"subParts\":["
        "{\"partId\":\"1\",\"type\":\"text/plain\"},{\"partId\":\"2\",\"type\":\"text/html\"}]}}";
    static const char full[] =
        "{\"textBody\":[{\"partId\":\"1\",\"type\":\"text/plain\"}],"
        "\"htmlBody\":[{\"partId\":\"2\",\"type\":\"text/html\"}],"
        "\"bodyValues\":{"
        "\"1\":{\"value\":\"Hello stored\",\"isTruncated\":false,\"isEncodingProblem\":false},"
        "\"2\":{\"value\":\"<p>Hi</p>\",\"isTruncated\":false,\"isEncodingProblem\":false}},"
        "\"bodyStructure\":{\"partId\":\"0\",\"type\":\"multipart/mixed\",\"subParts\":["
        "{\"partId\":\"1\",\"type\":\"text/plain\"},{\"partId\":\"2\",\"type\":\"text/html\"},"
        "{\"partId\":\"3\",\"type\":\"image/png\",\"name\":\"a.png\",\"size\":68,"
        "\"cid\":\"<logo@pavillion.test>\",\"disposition\":\"inline\"}]}}";
    static const char sql[] =
        "INSERT INTO account_state (account_id) VALUES ('foods');"
        "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('foods/a1', 'foods', 'a1');"
        "INSERT INTO email (rowid, ra_id, id, body_state) VALUES "
        "(9, 'foods/a1', 'trunc', 'none'), (10, 'foods/a1', 'full', 'none');";
    json_t *root;
    json_t *data;
    json_t *part;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);
    TEST_ASSERT_EQUAL_INT(1, pav_body_apply_jmap(9, "foods/a1", trunc));
    {
        char path[160];

        snprintf(path, sizeof(path), "%s/default.sqlite", g_cfg_dir);
        TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE rowid=9 AND body_state='none'"));
        TEST_ASSERT_EQUAL_INT(
            1, scalar_int(path, "SELECT count(*) FROM email WHERE rowid=9 AND list_id='list.example'"));
    }
    TEST_ASSERT_EQUAL_INT(0, pav_body_apply_jmap(10, "foods/a1", full));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:full\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "text")), "Hello stored"));
    TEST_ASSERT_NULL(json_object_get(data, "htmlSanitized"));
    TEST_ASSERT_EQUAL_STRING("pav-html://mail/10", json_string_value(json_object_get(data, "htmlUrl")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "links")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "hasRemote")));
    {
        PavBytes page;

        memset(&page, 0, sizeof(page));
        TEST_ASSERT_EQUAL_INT(0, pav_protocol(
                                  "{\"scheme\":\"pav-html\",\"url\":\"pav-html://mail/10\",\"method\":\"GET\"}", &page));
        TEST_ASSERT_EQUAL_INT(200, page.status);
        TEST_ASSERT_NOT_NULL(page.body);
        TEST_ASSERT_NOT_NULL(strstr((char *)page.body, ">Hi<"));
        TEST_ASSERT_NULL(strstr((char *)page.body, "pav-sentinel"));
        TEST_ASSERT_NOT_NULL(strstr(page.headers_json, "default-src 'none'"));
        pavillion_free(page.headers_json);
        pavillion_free(page.body);
    }
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(data, "attachments")));
    part = json_array_get(json_object_get(data, "attachments"), 0);
    TEST_ASSERT_EQUAL_STRING("3", json_string_value(json_object_get(part, "partId")));
    TEST_ASSERT_EQUAL_STRING("image/png", json_string_value(json_object_get(part, "mime")));
    TEST_ASSERT_EQUAL_STRING("logo@pavillion.test", json_string_value(json_object_get(part, "cid")));
    TEST_ASSERT_EQUAL_STRING("inline", json_string_value(json_object_get(part, "disposition")));
    TEST_ASSERT_EQUAL_INT(68, (int)json_integer_value(json_object_get(part, "size")));
    json_decref(root);
}


void test_body_select_prefetch_window(void) {
    static const char sql[] =
        "INSERT INTO account_state (account_id) VALUES ('foods'), ('other');"
        "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES "
        "('foods/a1', 'foods', 'a1'), ('other/b1', 'other', 'b1');"
        "INSERT INTO email (rowid, ra_id, id, received_at, body_state) VALUES "
        "(1, 'foods/a1', 'new', 1700000000000, 'none'),"
        "(2, 'foods/a1', 'old', 1697321600000, 'none'),"
        "(3, 'foods/a1', 'mid', 1698000000000, 'evicted'),"
        "(4, 'foods/a1', 'fail', 1700000000000, 'failed'),"
        "(5, 'foods/a1', 'got', 1700000000000, 'fetched'),"
        "(6, 'other/b1', 'x', 1700000000000, 'none'),"
        "(7, 'foods/a1', 'newer', 1700000000001, 'none'),"
        "(8, 'foods/a1', 'stale', 1697321600000, 'fetched');"
        "INSERT INTO body_cache (email_rowid, store_version) VALUES (5, 1), (8, 0);";
    char path[160];
    int64_t ids[8];
    int n = -1;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);
    snprintf(path, sizeof(path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(8, scalar_int(path, "SELECT count(*) FROM email"));
    TEST_ASSERT_EQUAL_INT(0, pav_body_select("foods", "none", 1700000000000LL, 8, ids, &n));
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_INT64(8, ids[0]);
    TEST_ASSERT_EQUAL_INT(0, pav_body_select("foods", "recent", 1700000000000LL, 2, ids, &n));
    TEST_ASSERT_EQUAL_INT(2, n);
    TEST_ASSERT_EQUAL_INT64(7, ids[0]);
    TEST_ASSERT_EQUAL_INT64(1, ids[1]);
    TEST_ASSERT_EQUAL_INT(0, pav_body_select("foods", "all", 1700000000000LL, 8, ids, &n));
    TEST_ASSERT_EQUAL_INT(5, n);
    TEST_ASSERT_EQUAL_INT64(7, ids[0]);
    TEST_ASSERT_EQUAL_INT64(1, ids[1]);
    TEST_ASSERT_EQUAL_INT64(3, ids[2]);
    TEST_ASSERT_EQUAL_INT64(8, ids[3]);
    TEST_ASSERT_EQUAL_INT64(2, ids[4]);
    TEST_ASSERT_EQUAL_INT(0, pav_body_select("other", "all", 1700000000000LL, 8, ids, &n));
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_INT64(6, ids[0]);
}


void test_body_index_once(void) {
    const size_t html_pad = (2u * 1024u * 1024u) + 64u;
    const size_t plain_pad = (1u * 1024u * 1024u) + 64u;
    const char *html_head = "From: Ann <a@b>\r\n"
                            "Subject: Big\r\n"
                            "MIME-Version: 1.0\r\n"
                            "Content-Type: multipart/alternative; boundary=\"b\"\r\n"
                            "\r\n"
                            "--b\r\n"
                            "Content-Type: text/plain; charset=utf-8\r\n"
                            "\r\n"
                            "Open this in a browser\r\n"
                            "--b\r\n"
                            "Content-Type: text/html; charset=utf-8\r\n"
                            "\r\n"
                            "<html><body><p>TAILWORD</p><svg>SVGSECRET</svg> ";
    const char *html_tail = " ENDWORD</body></html>\r\n--b--\r\n";
    const char *plain_head = "From: Ann <a@b>\r\n"
                             "Subject: Plain\r\n"
                             "MIME-Version: 1.0\r\n"
                             "Content-Type: text/plain; charset=utf-8\r\n"
                             "\r\n"
                             "HEADWORD\n";
    const char *plain_tail = "ENDPLAIN\n";
    char *raw;
    size_t head_n;
    size_t tail_n;
    char html_path[4096];
    char text_path[4096];
    char *indexed = NULL;
    char *file = NULL;
    char *reply = NULL;
    json_t *root;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    head_n = strlen(html_head);
    tail_n = strlen(html_tail);
    raw = malloc(head_n + html_pad + tail_n + 1);
    TEST_ASSERT_NOT_NULL(raw);
    memcpy(raw, html_head, head_n);
    memset(raw + head_n, 'B', html_pad);
    memcpy(raw + head_n + html_pad, html_tail, tail_n + 1);
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", raw, head_n + html_pad + tail_n));
    free(raw);

    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-html:1", html_path, sizeof(html_path)));
    TEST_ASSERT_TRUE(pav_file_size(html_path) > (int64_t)(2u * 1024u * 1024u));
    file = slurp(html_path);
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_NOT_NULL(strstr(file, "ENDWORD"));
    TEST_ASSERT_NOT_NULL(strstr(file, "SVGSECRET"));
    free(file);
    TEST_ASSERT_EQUAL_INT(0, pav_fts_indexed_body_read(1, &indexed));
    TEST_ASSERT_NOT_NULL(indexed);
    TEST_ASSERT_NOT_NULL(strstr(indexed, "TAILWORD"));
    TEST_ASSERT_NULL(strstr(indexed, "SVGSECRET"));
    TEST_ASSERT_NULL(strstr(indexed, "ENDWORD"));
    TEST_ASSERT_NULL(strstr(indexed, "browser"));
    free(indexed);
    indexed = NULL;

    root = call_reply("search.run", "{\"query\":\"TAILWORD\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"browser\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(data, "text")), "browser"));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "textOmitted")));
    TEST_ASSERT_NULL(json_object_get(data, "htmlSanitized"));
    TEST_ASSERT_EQUAL_STRING("pav-html://mail/1", json_string_value(json_object_get(data, "htmlUrl")));
    TEST_ASSERT_TRUE(json_is_array(json_object_get(data, "links")));
    reply = json_dumps(data, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL(reply);
    TEST_ASSERT_NULL(strstr(reply, "SVGSECRET"));
    TEST_ASSERT_NULL(strstr(reply, "ENDWORD"));
    TEST_ASSERT_NULL(strstr(reply, "TAILWORD"));
    free(reply);
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, remove(html_path));
    TEST_ASSERT_EQUAL_INT(0, pav_fts_indexed_body_read(1, &indexed));
    TEST_ASSERT_NOT_NULL(strstr(indexed, "TAILWORD"));
    free(indexed);
    indexed = NULL;
    root = call_reply("search.run", "{\"query\":\"TAILWORD\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"inlineMb\":1}}");
    assert_ok(root);
    json_decref(root);
    head_n = strlen(plain_head);
    tail_n = strlen(plain_tail);
    raw = malloc(head_n + plain_pad + tail_n + 1);
    TEST_ASSERT_NOT_NULL(raw);
    memcpy(raw, plain_head, head_n);
    memset(raw + head_n, 'C', plain_pad);
    memcpy(raw + head_n + plain_pad, plain_tail, tail_n + 1);
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", raw, head_n + plain_pad + tail_n));
    free(raw);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("foods/a1", "body-text:1", text_path, sizeof(text_path)));
    TEST_ASSERT_TRUE(pav_file_size(text_path) > (int64_t)(1u * 1024u * 1024u));
    file = slurp(text_path);
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_NOT_NULL(strstr(file, "HEADWORD"));
    TEST_ASSERT_NOT_NULL(strstr(file, "ENDPLAIN"));
    free(file);
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "text")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "textOmitted")));
    reply = json_dumps(data, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL(reply);
    TEST_ASSERT_NULL(strstr(reply, "HEADWORD"));
    TEST_ASSERT_NULL(strstr(reply, "ENDPLAIN"));
    free(reply);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, pav_fts_indexed_body_read(1, &indexed));
    TEST_ASSERT_NOT_NULL(strstr(indexed, "HEADWORD"));
    TEST_ASSERT_NULL(strstr(indexed, "ENDPLAIN"));
    free(indexed);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_body_email_get_request);
    RUN_TEST(test_body_after_email_get_skips_download);
    RUN_TEST(test_message_get_cached);
    RUN_TEST(test_text_stats);
    RUN_TEST(test_message_get_body_stats);
    RUN_TEST(test_message_get_html_pane);
    RUN_TEST(test_message_print);
    RUN_TEST(test_print_pdf_path);
    RUN_TEST(test_message_get_cid_pane);
    RUN_TEST(test_message_get_args);
    RUN_TEST(test_message_get_trusted);
    RUN_TEST(test_body_apply_jmap);
    RUN_TEST(test_body_select_prefetch_window);
    RUN_TEST(test_body_index_once);
    return UNITY_END();
}
