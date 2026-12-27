#include "harness.h"
#include "unity.h"

static void wait_ready(const char *id, char *path, size_t path_n, char *got, size_t got_n) {
    char sql[160];

    start_queue_account(id, path, path_n, got, got_n);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM identity WHERE ra_id='%s/a1'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM mailbox WHERE ra_id='%s/a1' AND role='drafts'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
}

static const char *data_str(json_t *root, const char *key) {
    json_t *data = json_object_get(root, "data");

    return json_string_value(json_object_get(data, key));
}

static json_t *addr0(json_t *root, const char *key) {
    json_t *list = json_object_get(json_object_get(root, "data"), key);

    return json_is_array(list) && json_array_size(list) > 0 ? json_array_get(list, 0) : NULL;
}

void test_draft_new_reply_sets_headers(void) {
    char path[160];
    char got[192];
    char args[160];
    json_t *root;
    json_t *refs;
    const char *id;
    const char *irt;

    wait_ready("drep", path, sizeof(path), got, sizeof(got));
    snprintf(args, sizeof(args), "{\"mode\":\"reply\",\"sourceId\":\"msg:drep/a1:e1\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    id = data_str(root, "id");
    irt = data_str(root, "inReplyTo");
    TEST_ASSERT_NOT_NULL(id);
    TEST_ASSERT_NOT_NULL(irt);
    TEST_ASSERT_EQUAL_STRING("<e1@test-a.local>", irt);
    refs = json_object_get(json_object_get(root, "data"), "references");
    TEST_ASSERT_TRUE(json_is_array(refs));
    TEST_ASSERT_TRUE(json_array_size(refs) >= 1);
    TEST_ASSERT_EQUAL_STRING("<e1@test-a.local>", json_string_value(json_array_get(refs, json_array_size(refs) - 1)));
    json_decref(root);
    remove_fixture_account("drep");
}

void test_draft_local_autosave(void) {
    char path[160];
    char got[192];
    char args[256];
    json_t *root;
    const char *id;

    wait_ready("dloc", path, sizeof(path), got, sizeof(got));
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    id = data_str(root, "id");
    TEST_ASSERT_NOT_NULL(id);
    snprintf(args, sizeof(args),
             "{\"id\":\"%s\",\"subject\":\"Keep me\",\"text\":\"local body\",\"to\":[{\"name\":\"\",\"email\":\"pat@example.com\"}],"
             "\"replyTo\":[{\"name\":\"\",\"email\":\"reply@example.com\"}]}",
             id);
    json_decref(root);
    root = call_reply("draft.save", args);
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("Keep me", data_str(root, "subject"));
    TEST_ASSERT_EQUAL_STRING("local body", data_str(root, "text"));
    TEST_ASSERT_TRUE(json_is_array(json_object_get(json_object_get(root, "data"), "replyTo")));
    TEST_ASSERT_EQUAL_STRING("reply@example.com",
                             json_string_value(json_object_get(json_array_get(json_object_get(json_object_get(root, "data"), "replyTo"), 0),
                                                               "email")));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM draft_local WHERE json LIKE '%local body%'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
                                       "SELECT count(*) FROM email e JOIN email_mailbox m ON m.email_rowid = e.rowid "
                                       "JOIN mailbox b ON b.ra_id = m.ra_id AND b.id = m.mailbox_id "
                                       "WHERE e.ra_id='dloc/a1' AND b.role='drafts' AND e.subject='Keep me'"));
    remove_fixture_account("dloc");
}

void test_draft_server_replace_destroys_old(void) {
    char path[160];
    char got[192];
    char args[256];
    char saved[128];
    char first[128];
    char second[128];
    json_t *root;
    const char *id;
    const char *sid;

    wait_ready("dsrv", path, sizeof(path), got, sizeof(got));
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    id = data_str(root, "id");
    TEST_ASSERT_NOT_NULL(id);
    snprintf(saved, sizeof(saved), "%s", id);
    snprintf(args, sizeof(args), "{\"id\":\"%s\",\"subject\":\"One\",\"text\":\"first\",\"server\":true}", saved);
    json_decref(root);
    root = call_reply("draft.save", args);
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "dsrv", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM sync_state WHERE ra_id='dsrv/a1' AND type='Email' AND state != ''"));
    snprintf(args, sizeof(args), "{\"id\":\"%s\"}", saved);
    root = call_reply("draft.get", args);
    assert_ok(root);
    sid = data_str(root, "serverEmailId");
    TEST_ASSERT_NOT_NULL(sid);
    TEST_ASSERT_TRUE(sid[0] != '\0');
    snprintf(first, sizeof(first), "%s", sid);
    json_decref(root);
    snprintf(args, sizeof(args), "{\"id\":\"%s\",\"subject\":\"Two\",\"text\":\"second\",\"server\":true}", saved);
    root = call_reply("draft.save", args);
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "dsrv", got, sizeof(got));
    snprintf(args, sizeof(args), "{\"id\":\"%s\"}", saved);
    root = call_reply("draft.get", args);
    assert_ok(root);
    sid = data_str(root, "serverEmailId");
    TEST_ASSERT_NOT_NULL(sid);
    snprintf(second, sizeof(second), "%s", sid);
    json_decref(root);
    TEST_ASSERT_TRUE(strcmp(first, second) != 0);
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dsrv/a1' AND id='c1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dsrv/a1' AND subject='Two' AND draft=1"));
    remove_fixture_account("dsrv");
}

void test_draft_format_and_sanitize(void) {
    char path[160];
    char got[192];
    char args[320];
    json_t *root;
    const char *id;
    const char *html;

    wait_ready("dfmt", path, sizeof(path), got, sizeof(got));
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("html", data_str(root, "format"));
    id = data_str(root, "id");
    TEST_ASSERT_NOT_NULL(id);
    snprintf(args, sizeof(args),
             "{\"id\":\"%s\",\"html\":\"<p class=\\\"keep\\\">Hi</p><script>alert(1)</script>\"}", id);
    json_decref(root);
    root = call_reply("draft.save", args);
    assert_ok(root);
    html = data_str(root, "html");
    TEST_ASSERT_NOT_NULL(html);
    TEST_ASSERT_NOT_NULL(strstr(html, "keep"));
    TEST_ASSERT_NULL(strstr(html, "script"));
    TEST_ASSERT_NOT_NULL(strstr(data_str(root, "text"), "Hi"));
    json_decref(root);
    root = call_reply("html.sanitize", "{\"html\":\"<p>Safe</p><script>x</script>\"}");
    assert_ok(root);
    TEST_ASSERT_NULL(strstr(data_str(root, "html"), "script"));
    TEST_ASSERT_NOT_NULL(strstr(data_str(root, "text"), "Safe"));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "wordCount")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(root, "data"), "readingGrade")));
    json_decref(root);
    root = call_reply("html.sanitize", "{\"text\":\"one two three\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("", data_str(root, "html"));
    TEST_ASSERT_EQUAL_STRING("one two three", data_str(root, "text"));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "wordCount")));
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"composeFormat\":\"plain\"}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("plain", data_str(root, "format"));
    json_decref(root);
    remove_fixture_account("dfmt");
}

void test_draft_survives_restart(void) {
    char path[160];
    char got[192];
    char args[256];
    char dir[512];
    char saved[128];
    json_t *root;
    const char *id;

    wait_ready("drst", path, sizeof(path), got, sizeof(got));
    snprintf(dir, sizeof(dir), "%s", g_cfg_dir);
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    id = data_str(root, "id");
    TEST_ASSERT_NOT_NULL(id);
    snprintf(saved, sizeof(saved), "%s", id);
    snprintf(args, sizeof(args), "{\"id\":\"%s\",\"subject\":\"After kill\",\"text\":\"still here\"}", saved);
    json_decref(root);
    root = call_reply("draft.save", args);
    assert_ok(root);
    json_decref(root);
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    snprintf(args, sizeof(args), "{\"id\":\"%s\"}", saved);
    root = call_reply("draft.get", args);
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("After kill", data_str(root, "subject"));
    TEST_ASSERT_EQUAL_STRING("still here", data_str(root, "text"));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM draft_local"));
    remove_fixture_account("drst");
}

void test_identity_choice_order(void) {
    char path[160];
    char got[192];
    json_t *root;

    wait_ready("idor", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_TRUE(exec_sql(path,
                              "INSERT INTO identity (ra_id, id, name, email, may_delete) "
                              "VALUES ('idor/a1', 'idn-alias', 'Alias', 'alias@test-a.local', 0)"));
    TEST_ASSERT_TRUE(exec_sql(path,
                              "UPDATE email SET to_json='[{\"name\":\"Other\",\"email\":\"other@example.com\"}]', "
                              "cc_json='[{\"name\":\"Alias\",\"email\":\"alias@test-a.local\"}]' "
                              "WHERE ra_id='idor/a1' AND id='e1'"));
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:idor/a1:e1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("idn-alias", data_str(root, "identityId"));
    json_decref(root);
    TEST_ASSERT_TRUE(exec_sql(path,
                              "UPDATE email SET to_json='[{\"name\":\"Andrew\",\"email\":\"andrew@test-a.local\"}]' "
                              "WHERE ra_id='idor/a1' AND id='e1'"));
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:idor/a1:e1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("idn-andrew", data_str(root, "identityId"));
    json_decref(root);
    remove_fixture_account("idor");
}

void test_reply_all_removes_self(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *to0;
    json_t *cc;
    size_t i;
    int saw_bea = 0;
    int saw_self = 0;

    wait_ready("dral", path, sizeof(path), got, sizeof(got));
    root = call_reply("draft.new", "{\"mode\":\"reply_all\",\"sourceId\":\"msg:dral/a1:e1\"}");
    assert_ok(root);
    to0 = addr0(root, "to");
    TEST_ASSERT_NOT_NULL(to0);
    TEST_ASSERT_EQUAL_STRING("ann@example.com", json_string_value(json_object_get(to0, "email")));
    cc = json_object_get(json_object_get(root, "data"), "cc");
    TEST_ASSERT_TRUE(json_is_array(cc));
    for (i = 0; i < json_array_size(cc); i++) {
        const char *email = json_string_value(json_object_get(json_array_get(cc, i), "email"));

        if (email != NULL && strcmp(email, "bea@example.com") == 0) {
            saw_bea = 1;
        }
        if (email != NULL && strcmp(email, "andrew@test-a.local") == 0) {
            saw_self = 1;
        }
    }
    TEST_ASSERT_EQUAL_INT(1, saw_bea);
    TEST_ASSERT_EQUAL_INT(0, saw_self);
    json_decref(root);
    remove_fixture_account("dral");
}

void test_subject_prefix_once(void) {
    char path[160];
    char got[192];
    json_t *root;

    wait_ready("dsub", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_TRUE(exec_sql(path, "UPDATE email SET subject='Re: Hello 1' WHERE ra_id='dsub/a1' AND id='e1'"));
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:dsub/a1:e1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("Re: Hello 1", data_str(root, "subject"));
    json_decref(root);
    TEST_ASSERT_TRUE(exec_sql(path, "UPDATE email SET subject='Hello 1' WHERE ra_id='dsub/a1' AND id='e1'"));
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:dsub/a1:e1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("Re: Hello 1", data_str(root, "subject"));
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"forward\",\"sourceId\":\"msg:dsub/a1:e1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("Fwd: Hello 1", data_str(root, "subject"));
    json_decref(root);
    remove_fixture_account("dsub");
}

void test_attribution_24h_vancouver(void) {
    char path[160];
    char got[192];
    json_t *root;
    const char *text;

    wait_ready("datr", path, sizeof(path), got, sizeof(got));
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:datr/a1:e1\"}");
    assert_ok(root);
    text = data_str(root, "text");
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_NOT_NULL(strstr(text, "On 2023-11-14 14:12, Ann <ann@example.com> wrote:"));
    TEST_ASSERT_NOT_NULL(strstr(text, "| "));
    TEST_ASSERT_EQUAL_STRING("", data_str(root, "quoteHtml"));
    TEST_ASSERT_EQUAL_STRING("", data_str(root, "quoteText"));
    TEST_ASSERT_NOT_NULL(strstr(data_str(root, "html"), "<blockquote"));
    TEST_ASSERT_NOT_NULL(strstr(data_str(root, "html"), "wrote:"));
    TEST_ASSERT_NOT_NULL(strstr(data_str(root, "html"), "<p><br></p>"));
    json_decref(root);
    remove_fixture_account("datr");
}

void test_contact_autocomplete_recents(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *matches;

    wait_ready("dacm", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_TRUE(exec_sql(path,
                              "INSERT INTO recent_address (email, name, last_used, count) "
                              "VALUES ('pat@example.com', 'Pat', 1700000000000, 3)"));
    root = call_reply("contact.autocomplete", "{\"prefix\":\"pat\"}");
    assert_ok(root);
    matches = json_object_get(json_object_get(root, "data"), "matches");
    TEST_ASSERT_TRUE(json_is_array(matches));
    TEST_ASSERT_TRUE(json_array_size(matches) >= 1);
    TEST_ASSERT_EQUAL_STRING("pat@example.com",
                             json_string_value(json_object_get(json_array_get(matches, 0), "email")));
    json_decref(root);
    remove_fixture_account("dacm");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_draft_new_reply_sets_headers);
    RUN_TEST(test_draft_local_autosave);
    RUN_TEST(test_draft_server_replace_destroys_old);
    RUN_TEST(test_draft_format_and_sanitize);
    RUN_TEST(test_draft_survives_restart);
    RUN_TEST(test_identity_choice_order);
    RUN_TEST(test_reply_all_removes_self);
    RUN_TEST(test_subject_prefix_once);
    RUN_TEST(test_attribution_24h_vancouver);
    RUN_TEST(test_contact_autocomplete_recents);
    return UNITY_END();
}
