#include "harness.h"
#include "unity.h"


void test_account_list_empty(void) {
    json_t *root = NULL;
    json_t *data;
    json_t *accounts;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.list", "{}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(data);
    accounts = json_object_get(data, "accounts");
    TEST_ASSERT_NOT_NULL(accounts);
    TEST_ASSERT_TRUE(json_is_array(accounts));
    TEST_ASSERT_EQUAL_INT(0, json_array_size(accounts));
    json_decref(root);
    pavillion_stop();
}


void test_account_list_has_no_secret(void) {
    json_t *root = NULL;
    char *text;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"mail\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, json_array_size(
        json_object_get(json_object_get(root, "data"), "accounts")));
    text = json_dumps(root, JSON_COMPACT);
    TEST_ASSERT_NULL(strstr(text, "p@ssw0rd"));
    TEST_ASSERT_NULL(strstr(text, "\"secret\""));
    free(text);
    json_decref(root);
    pavillion_stop();
}


void test_account_print_selected_settings(void) {
    static const char request[] = "{\"scheme\":\"pav-html\",\"url\":\"pav-html://print/1\",\"method\":\"GET\"}";
    json_t *root;
    json_t *data;
    PavBytes page = {0};
    const char *html;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"id\":\"other\",\"kind\":\"imap\",\"mailVia\":\"imap\",\"enabled\":false,"
        "\"username\":\"other-user\",\"secret\":\"other-password\","
        "\"imapHost\":\"imap.other.example\",\"imapPort\":993,\"imapSecurity\":\"ssl\","
        "\"smtpHost\":\"smtp.other.example\",\"smtpPort\":587,\"smtpSecurity\":\"starttls\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.add",
        "{\"id\":\"work\",\"name\":\"Work <script> & \\\"Team\\\"\",\"kind\":\"jmap\",\"enabled\":false,"
        "\"sessionUrl\":\"https://mail.example/jmap?token=query-value#private-fragment\","
        "\"apiUrl\":\"https://user:url-password@mail.example/api\","
        "\"username\":\"alice@example.com\",\"secret\":\"saved-password\","
        "\"caFile\":\"/tmp/nonexistent&bundle.pem\",\"icon\":\"<i class=\\\"fa-solid fa-star\\\"></i>\"}");
    assert_ok(root);
    json_decref(root);

    pav_platform_fake_set_locked(1);
    root = call_reply("account.print", "{\"id\":\"work\"}");
    pav_platform_fake_set_locked(0);
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(1, json_object_size(data));
    TEST_ASSERT_EQUAL_STRING("pav-html://print/1", json_string_value(json_object_get(data, "url")));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(request, &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    html = (const char *)page.body;
    TEST_ASSERT_NOT_NULL(html);
    TEST_ASSERT_NOT_NULL(strstr(html, "Work &lt;script&gt; &amp; &quot;Team&quot;"));
    TEST_ASSERT_NOT_NULL(strstr(html, "alice@example.com"));
    TEST_ASSERT_NOT_NULL(strstr(html, "https://mail.example/jmap"));
    TEST_ASSERT_NOT_NULL(strstr(html, "nonexistent&amp;bundle.pem"));
    TEST_ASSERT_NULL(strstr(html, "<script"));
    TEST_ASSERT_NULL(strstr(html, "fa-star"));
    TEST_ASSERT_NULL(strstr(html, "other-user"));
    TEST_ASSERT_NULL(strstr(html, "imap.other.example"));
    TEST_ASSERT_NULL(strstr(html, "password"));
    TEST_ASSERT_NULL(strstr(html, "query-value"));
    TEST_ASSERT_NULL(strstr(html, "private-fragment"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    root = call_reply("account.print", "{\"id\":\"other\"}");
    assert_ok(root);
    json_decref(root);
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(request, &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    html = (const char *)page.body;
    TEST_ASSERT_NOT_NULL(html);
    TEST_ASSERT_NOT_NULL(strstr(html, "imap.other.example"));
    TEST_ASSERT_NOT_NULL(strstr(html, "993"));
    TEST_ASSERT_NOT_NULL(strstr(html, "starttls"));
    TEST_ASSERT_NULL(strstr(html, "alice@example.com"));
    TEST_ASSERT_NULL(strstr(html, "other-password"));
    pavillion_free(page.headers_json);
    pavillion_free(page.body);
    root = call_reply("account.remove", "{\"id\":\"work\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.remove", "{\"id\":\"other\"}");
    assert_ok(root);
    json_decref(root);
    pavillion_stop();
}


void test_account_print_invalid_or_unknown_id(void) {
    static const char *const invalid[] = {
        "{}", "{\"id\":null}", "{\"id\":4}", "{\"id\":\"\"}", "{\"id\":\"bad id\"}",
        "{\"id\":\"work\",\"name\":\"unsaved\"}"
    };
    size_t i;
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        root = call_reply("account.print", invalid[i]);
        assert_call_error(root, "bad_args", "id");
        json_decref(root);
    }
    root = call_reply("account.print", "{\"id\":\"missing\"}");
    assert_call_error(root, "not_found", "account");
    json_decref(root);
    pavillion_stop();
}


void test_account_add_assigns_next_number(void) {
    json_t *root = NULL;
    json_t *acct;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"mail\"}");
    assert_ok(root);
    acct = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(acct);
    TEST_ASSERT_EQUAL_STRING("001", json_string_value(json_object_get(acct, "number")));
    TEST_ASSERT_EQUAL_STRING("mail", json_string_value(json_object_get(acct, "id")));
    TEST_ASSERT_EQUAL_STRING("jmap", json_string_value(json_object_get(acct, "kind")));
    TEST_ASSERT_EQUAL_STRING("https://example.com/jmap",
        json_string_value(json_object_get(acct, "sessionUrl")));
    TEST_ASSERT_EQUAL_STRING("alice",
        json_string_value(json_object_get(acct, "username")));
    TEST_ASSERT_EQUAL_STRING("basic",
        json_string_value(json_object_get(acct, "auth")));
    json_decref(root);
    pavillion_stop();
}


void test_account_rejects_http_url(void) {
    json_t *root = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"http://insecure.com/jmap\","
        "\"username\":\"bob\",\"secret\":\"s3cret\",\"id\":\"sec\"}");
    assert_call_error(root, "bad_args", "https");
    json_decref(root);
    pavillion_stop();
}


void test_account_numbers_never_reused(void) {
    json_t *root = NULL;
    json_t *acct;
    json_t *list_root;
    json_t *accounts;
    const char *num1;
    const char *num2;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://a.com/jmap\","
        "\"username\":\"u\",\"secret\":\"s\",\"id\":\"a\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"imap\",\"sessionUrl\":\"https://b.com/imap\","
        "\"username\":\"u2\",\"secret\":\"s2\",\"id\":\"b\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.list", "{}");
    accounts = json_object_get(json_object_get(root, "data"), "accounts");
    TEST_ASSERT_EQUAL_INT(2, json_array_size(accounts));
    num1 = json_string_value(
        json_object_get(json_array_get(accounts, 0), "number"));
    num2 = json_string_value(
        json_object_get(json_array_get(accounts, 1), "number"));
    TEST_ASSERT_EQUAL_STRING("001", num1);
    TEST_ASSERT_EQUAL_STRING("002", num2);
    json_decref(root);
    root = call_reply("account.remove", "{\"id\":\"a\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"imap\",\"sessionUrl\":\"https://c.com/imap\","
        "\"username\":\"u3\",\"secret\":\"s3\",\"id\":\"c\"}");
    assert_ok(root);
    json_decref(root);
    list_root = call_reply("account.list", "{}");
    accounts = json_object_get(json_object_get(list_root, "data"), "accounts");
    for (size_t i = 0; i < json_array_size(accounts); i++) {
        acct = json_array_get(accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));
        if (strcmp(id, "c") == 0) {
            const char *num = json_string_value(json_object_get(acct, "number"));
            TEST_ASSERT_EQUAL_STRING("003", num);
        }
    }
    json_decref(list_root);
    pavillion_stop();
}


void test_account_add_rolls_back_on_profile_write_failure(void) {
    json_t *root = NULL;
    char *secret_val = NULL;
    char db_path[160];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    pav_platform_fake_abort_next_write();
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"fail\"}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0,
        json_array_size(json_object_get(json_object_get(root, "data"), "accounts")));
    json_decref(root);
    snprintf(db_path, sizeof(db_path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='fail'"));
    TEST_ASSERT_EQUAL_INT(PAV_SECRET_MISSING,
        pav_secret_get("pavillion", "default/fail", &secret_val));
    TEST_ASSERT_NULL(secret_val);
    pavillion_stop();
}


void test_account_state_restored_on_boot(void) {
    json_t *root = NULL;
    json_t *accounts;
    char db_path[160];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"wipe\"}");
    assert_ok(root);
    json_decref(root);
    snprintf(db_path, sizeof(db_path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(1,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='wipe'"));
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(1,
        exec_sql(db_path, "DELETE FROM account_state WHERE account_id='wipe'"));
    TEST_ASSERT_EQUAL_INT(0,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='wipe'"));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(1,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='wipe'"));
    root = call_reply("account.list", "{}");
    assert_ok(root);
    accounts = json_object_get(json_object_get(root, "data"), "accounts");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(accounts));
    json_decref(root);
    root = call_reply("account.remove", "{\"id\":\"wipe\"}");
    assert_ok(root);
    json_decref(root);
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='wipe'"));
    root = call_reply("account.list", "{}");
    assert_ok(root);
    accounts = json_object_get(json_object_get(root, "data"), "accounts");
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(accounts));
    json_decref(root);
    pavillion_stop();
}


void test_account_remove_purges(void) {
    json_t *root = NULL;
    char db_path[160];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"rm\"}");
    assert_ok(root);
    json_decref(root);
    snprintf(db_path, sizeof(db_path), "%s/default.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(1,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='rm'"));
    root = call_reply("account.remove", "{\"id\":\"rm\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0,
        scalar_int(db_path, "SELECT count(*) FROM account_state WHERE account_id='rm'"));
    pavillion_stop();
}


void test_account_remove_not_found(void) {
    json_t *root = NULL;
    json_t *error;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.remove", "{\"id\":\"nope\"}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    error = json_object_get(root, "error");
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING("not_found",
        json_string_value(json_object_get(error, "code")));
    json_decref(root);
    pavillion_stop();
}


void test_account_remove_requires_id(void) {
    json_t *root = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.remove", "{}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    root = call_reply("account.remove", "{\"purgeLocal\":true}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    pavillion_stop();
}


void test_account_update_patch(void) {
    json_t *root = NULL;
    json_t *acct;
    json_t *accounts;
    json_t *found = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"p@ssw0rd\",\"id\":\"upd\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.update",
        "{\"id\":\"upd\",\"patch\":{\"name\":\"UPDATED\",\"color\":\"#ff0000\"}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    accounts = json_object_get(json_object_get(root, "data"), "accounts");
    for (size_t i = 0; i < json_array_size(accounts); i++) {
        acct = json_array_get(accounts, i);
        if (strcmp(json_string_value(json_object_get(acct, "id")), "upd") == 0) {
            found = acct;
            break;
        }
    }
    TEST_ASSERT_NOT_NULL(found);
    TEST_ASSERT_EQUAL_STRING("UPDATED",
        json_string_value(json_object_get(found, "name")));
    TEST_ASSERT_EQUAL_STRING("#ff0000",
        json_string_value(json_object_get(found, "color")));
    json_decref(root);
    pavillion_stop();
}


void test_jmap_retarget_session(void) {
    const char *in =
        "{\"apiUrl\":\"https://mail.500foods.com/jmap/\","
        "\"downloadUrl\":\"https://mail.500foods.com/jmap/download/{accountId}/{blobId}/{name}?accept={type}\","
        "\"uploadUrl\":\"https://mail.500foods.com/jmap/upload/{accountId}/\","
        "\"eventSourceUrl\":\"https://mail.500foods.com/jmap/eventsource/?types={types}&ping={ping}\","
        "\"state\":\"s1\"}";
    char *out = NULL;
    json_t *root;

    TEST_ASSERT_EQUAL_INT(0, pav_jmap_retarget_session(in, "https://jmap.500foods.com/jmap/", &out));
    TEST_ASSERT_NOT_NULL(out);
    root = json_loads(out, 0, NULL);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_STRING("https://jmap.500foods.com/jmap/",
                             json_string_value(json_object_get(root, "apiUrl")));
    TEST_ASSERT_EQUAL_STRING(
        "https://jmap.500foods.com/jmap/download/{accountId}/{blobId}/{name}?accept={type}",
        json_string_value(json_object_get(root, "downloadUrl")));
    TEST_ASSERT_EQUAL_STRING("https://jmap.500foods.com/jmap/upload/{accountId}/",
                             json_string_value(json_object_get(root, "uploadUrl")));
    TEST_ASSERT_EQUAL_STRING("https://jmap.500foods.com/jmap/eventsource/?types={types}&ping={ping}",
                             json_string_value(json_object_get(root, "eventSourceUrl")));
    TEST_ASSERT_EQUAL_STRING("s1", json_string_value(json_object_get(root, "state")));
    json_decref(root);
    free(out);
    out = NULL;
    TEST_ASSERT_EQUAL_INT(-1, pav_jmap_retarget_session(in, "http://jmap.500foods.com/jmap/", &out));
    TEST_ASSERT_NULL(out);
}


void test_account_api_url_round_trip(void) {
    json_t *root = NULL;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);

    root = call_reply("account.add",
                      "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
                      "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"api\","
                      "\"apiUrl\":\"http://insecure.example/jmap/\"}");
    assert_call_error(root, "bad_args", "apiUrl");
    json_decref(root);

    root = call_reply("account.add",
                      "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
                      "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"api\","
                      "\"apiUrl\":\"https://mail.500foods.com/jmap/\","
                      "\"apiUrlDetected\":\"https://mail.500foods.com/jmap/\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("https://mail.500foods.com/jmap/",
                             json_string_value(json_object_get(data, "apiUrl")));
    TEST_ASSERT_EQUAL_STRING("https://mail.500foods.com/jmap/",
                             json_string_value(json_object_get(data, "apiUrlDetected")));
    json_decref(root);

    root = call_reply("account.update",
                      "{\"id\":\"api\",\"patch\":{\"apiUrl\":\"https://jmap.500foods.com/jmap/\"}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    data = json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 0);
    TEST_ASSERT_EQUAL_STRING("https://jmap.500foods.com/jmap/",
                             json_string_value(json_object_get(data, "apiUrl")));
    TEST_ASSERT_EQUAL_STRING("https://mail.500foods.com/jmap/",
                             json_string_value(json_object_get(data, "apiUrlDetected")));
    json_decref(root);

    root = call_reply("account.update", "{\"id\":\"api\",\"patch\":{\"apiUrl\":\"\"}}");
    assert_ok(root);
    TEST_ASSERT_NULL(json_object_get(json_object_get(root, "data"), "apiUrl"));
    json_decref(root);
    /* The fake keyring holds 32 secrets for the whole process. Drop this one. */
    root = call_reply("account.remove", "{\"id\":\"api\"}");
    assert_ok(root);
    json_decref(root);
    pavillion_stop();
}


void test_account_ca_file_round_trip(void) {
    json_t *root = NULL;
    json_t *data;
    json_t *packed;
    json_int_t stamped;

    packed = json_pack("{s:s}", "caFile", "/tmp/a.crt");
    TEST_ASSERT_NOT_NULL(packed);
    TEST_ASSERT_EQUAL_STRING("/tmp/a.crt", pav_account_ca_path(packed));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(packed, "caOn", json_false()));
    TEST_ASSERT_NULL(pav_account_ca_path(packed));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(packed, "caOn", json_true()));
    TEST_ASSERT_EQUAL_STRING("/tmp/a.crt", pav_account_ca_path(packed));
    json_decref(packed);
    TEST_ASSERT_NULL(pav_account_ca_path(NULL));

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);

    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"ca\",\"caFile\":7}");
    assert_call_error(root, "bad_args", "caFile");
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"ca\",\"caFile\":\"rel/ca.crt\"}");
    assert_call_error(root, "bad_args", "caFile");
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"ca\",\"modified\":1}");
    assert_call_error(root, "bad_args", "modified");
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"ca\",\"caOn\":1}");
    assert_call_error(root, "bad_args", "caOn");
    json_decref(root);

    pav_platform_fake_set_now_ms(1700000000000LL);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"pw\",\"id\":\"ca\",\"caFile\":\"/tmp/a.crt\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("/tmp/a.crt", json_string_value(json_object_get(data, "caFile")));
    stamped = json_integer_value(json_object_get(data, "modified"));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT64(1700000000000LL, stamped);

    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caFile\":false}}");
    assert_call_error(root, "bad_args", "caFile");
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"modified\":1700000000000}}");
    assert_call_error(root, "bad_args", "modified");
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caOn\":\"no\"}}");
    assert_call_error(root, "bad_args", "caOn");
    json_decref(root);

    pav_platform_fake_set_now_ms(1700000005000LL);
    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caFile\":\"/tmp/b.crt\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    stamped = json_integer_value(json_object_get(data, "modified"));
    TEST_ASSERT_EQUAL_STRING("/tmp/b.crt", json_string_value(json_object_get(data, "caFile")));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT64(1700000005000LL, stamped);

    root = call_reply("account.list", "{}");
    assert_ok(root);
    data = json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 0);
    TEST_ASSERT_EQUAL_STRING("/tmp/b.crt", json_string_value(json_object_get(data, "caFile")));
    json_decref(root);

    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caOn\":false}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "caOn")));
    TEST_ASSERT_EQUAL_STRING("/tmp/b.crt", json_string_value(json_object_get(data, "caFile")));
    TEST_ASSERT_NULL(pav_account_ca_path(data));
    json_decref(root);

    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caOn\":true}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("/tmp/b.crt", pav_account_ca_path(data));
    json_decref(root);

    root = call_reply("account.update", "{\"id\":\"ca\",\"patch\":{\"caFile\":\"\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_NULL(json_object_get(data, "caFile"));
    TEST_ASSERT_NULL(pav_account_ca_path(data));
    json_decref(root);
    pavillion_stop();
}


void test_account_set_secret(void) {
    char *secret = NULL;
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
        "\"username\":\"alice\",\"secret\":\"old-val\",\"id\":\"ss\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.set_secret",
        "{\"id\":\"ss\",\"secret\":\"new-val\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0,
        pav_secret_get("pavillion", "default/ss", &secret));
    TEST_ASSERT_EQUAL_STRING("new-val", secret);
    pav_secret_free(secret);
    root = call_reply("account.set_secret", "{\"secret\":\"x\"}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    root = call_reply("account.set_secret", "{\"id\":\"ss\"}");
    assert_call_error(root, "bad_args", "secret");
    json_decref(root);
    pavillion_stop();
}


void test_account_mail_via_round_trip(void) {
    json_t *root = NULL;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_platform_fake_set_locked(0);

    root = call_reply("account.add",
        "{\"kind\":\"imap\",\"mailVia\":\"imap\",\"username\":\"u\",\"secret\":\"s\",\"id\":\"partial\","
        "\"imapHost\":\"imap.example.com\",\"imapPort\":993,\"imapSecurity\":\"ssl\"}");
    assert_call_error(root, "bad_args", "SMTP");
    json_decref(root);

    root = call_reply("account.add",
        "{\"kind\":\"imap\",\"mailVia\":\"imap\",\"username\":\"u\",\"secret\":\"s\",\"id\":\"imaponly\","
        "\"imapHost\":\"imap.example.com\",\"imapPort\":993,\"imapSecurity\":\"ssl\","
        "\"smtpHost\":\"smtp.example.com\",\"smtpPort\":587,\"smtpSecurity\":\"starttls\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("imap", json_string_value(json_object_get(data, "kind")));
    TEST_ASSERT_EQUAL_STRING("imap", json_string_value(json_object_get(data, "mailVia")));
    TEST_ASSERT_NULL(json_object_get(data, "sessionUrl"));
    TEST_ASSERT_EQUAL_STRING("imap.example.com", json_string_value(json_object_get(data, "imapHost")));
    TEST_ASSERT_EQUAL_INT(993, (int)json_integer_value(json_object_get(data, "imapPort")));
    TEST_ASSERT_EQUAL_STRING("starttls", json_string_value(json_object_get(data, "smtpSecurity")));
    json_decref(root);

    root = call_reply("account.update",
        "{\"id\":\"imaponly\",\"patch\":{\"sessionUrl\":\"https://example.com/jmap\",\"kind\":\"jmap\","
        "\"mailVia\":\"imap\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("jmap", json_string_value(json_object_get(data, "kind")));
    TEST_ASSERT_EQUAL_STRING("https://example.com/jmap", json_string_value(json_object_get(data, "sessionUrl")));
    TEST_ASSERT_EQUAL_STRING("imap", json_string_value(json_object_get(data, "mailVia")));
    json_decref(root);

    root = call_reply("account.update",
        "{\"id\":\"imaponly\",\"patch\":{\"imapHost\":\"\",\"mailVia\":\"jmap\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("jmap", json_string_value(json_object_get(data, "mailVia")));
    TEST_ASSERT_NULL(json_object_get(data, "imapHost"));
    TEST_ASSERT_NULL(json_object_get(data, "imapPort"));
    TEST_ASSERT_EQUAL_STRING("smtp.example.com", json_string_value(json_object_get(data, "smtpHost")));
    json_decref(root);

    root = call_reply("account.remove", "{\"id\":\"imaponly\"}");
    assert_ok(root);
    json_decref(root);
    pavillion_stop();
}


void test_account_email_stored(void) {
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"andrew@500foods.com\","
        "\"secret\":\"x\",\"id\":\"one\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("andrew@500foods.com",
        json_string_value(json_object_get(json_object_get(root, "data"), "email")));
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"andrew\","
        "\"secret\":\"x\",\"id\":\"two\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_object_get(root, "data"), "email")));
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"u\","
        "\"secret\":\"x\",\"id\":\"three\",\"email\":\"not an address\"}");
    TEST_ASSERT_EQUAL_STRING("bad_args",
        json_string_value(json_object_get(json_object_get(root, "error"), "code")));
    json_decref(root);

    root = call_reply("account.update", "{\"id\":\"two\",\"patch\":{\"email\":\"a@b.example\"}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"two\",\"patch\":{\"email\":\"a@\"}}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("a@b.example", json_string_value(json_object_get(
        json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 1), "email")));
    TEST_ASSERT_NOT_NULL(first_account(root));
    json_decref(root);
    pavillion_stop();
}


void test_account_email_migration(void) {
    json_t *doc = json_loads(
        "{\"accounts\":[{\"id\":\"a\",\"username\":\"me@x.example\"},{\"id\":\"b\",\"username\":\"me\"},"
        "{\"id\":\"c\",\"username\":\"me@x.example\",\"email\":\"kept@y.example\"}]}", 0, NULL);
    json_t *acc;

    TEST_ASSERT_NOT_NULL(doc);
    TEST_ASSERT_EQUAL_INT(3, pav_account_migrate_email(doc));
    acc = json_object_get(doc, "accounts");
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_array_get(acc, 2), "icon")));
    TEST_ASSERT_EQUAL_STRING("me@x.example", json_string_value(json_object_get(json_array_get(acc, 0), "email")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_array_get(acc, 1), "email")));
    TEST_ASSERT_EQUAL_STRING("kept@y.example", json_string_value(json_object_get(json_array_get(acc, 2), "email")));
    TEST_ASSERT_EQUAL_size_t(0, json_array_size(json_object_get(json_array_get(acc, 1), "capabilities")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_array_get(acc, 1), "capabilitiesChecked")));
    TEST_ASSERT_EQUAL_INT(0, pav_account_migrate_email(doc));
    json_decref(doc);
}


/* K-Q9: icon is "" by default, else a bounded FA HTML snippet, patchable. */
void test_account_icon_field(void) {
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"u\","
        "\"secret\":\"x\",\"id\":\"one\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_object_get(root, "data"), "icon")));
    json_decref(root);
    root = call_reply("account.add",
        "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\",\"username\":\"u\","
        "\"secret\":\"x\",\"id\":\"two\",\"icon\":\"<script>x</script>\"}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"one\",\"patch\":{\"icon\":\"<i class=\\\"fa-solid fa-briefcase\\\"></i>\"}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"one\",\"patch\":{\"icon\":\"<i onclick=\\\"x\\\"></i>\"}}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("account.list", "{}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("<i class=\"fa-solid fa-briefcase\"></i>", json_string_value(json_object_get(
        json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 0), "icon")));
    json_decref(root);
    pavillion_stop();
}


void test_remote_accounts_from_session(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char *body = NULL;
    PavJmapSession sess;
    char err[512];
    int rc;
    size_t i;
    size_t n;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    snprintf(session_url, sizeof(session_url), "%s/jmap/session", url);
    rc = net_get_once(session_url, ca, 200, &body, 5);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "fixture session GET must succeed");
    TEST_ASSERT_NOT_NULL(body);

    memset(&sess, 0, sizeof(sess));
    rc = pav_jmap_parse_session(body, strlen(body), &sess, err, sizeof(err));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "parse session for remote accounts");

    TEST_ASSERT_NOT_NULL(sess.accounts);
    n = json_array_size(sess.accounts);
    TEST_ASSERT_TRUE_MESSAGE(n >= 1, "fixture must expose at least 1 remote account");
    for (i = 0; i < n; i++) {
        json_t *acct = json_array_get(sess.accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));
        TEST_ASSERT_NOT_NULL(id);
        TEST_ASSERT_TRUE_MESSAGE(id[0] != '\0', "remote account id must be non-empty");
    }

    pav_jmap_session_free(&sess);
    free(body);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_account_list_empty);
    RUN_TEST(test_account_list_has_no_secret);
    RUN_TEST(test_account_print_selected_settings);
    RUN_TEST(test_account_print_invalid_or_unknown_id);
    RUN_TEST(test_account_add_assigns_next_number);
    RUN_TEST(test_account_rejects_http_url);
    RUN_TEST(test_account_numbers_never_reused);
    RUN_TEST(test_account_add_rolls_back_on_profile_write_failure);
    RUN_TEST(test_account_state_restored_on_boot);
    RUN_TEST(test_account_remove_purges);
    RUN_TEST(test_account_remove_not_found);
    RUN_TEST(test_account_remove_requires_id);
    RUN_TEST(test_account_update_patch);
    RUN_TEST(test_jmap_retarget_session);
    RUN_TEST(test_account_api_url_round_trip);
    RUN_TEST(test_account_ca_file_round_trip);
    RUN_TEST(test_account_set_secret);
    RUN_TEST(test_account_mail_via_round_trip);
    RUN_TEST(test_account_email_stored);
    RUN_TEST(test_account_email_migration);
    RUN_TEST(test_account_icon_field);
    RUN_TEST(test_remote_accounts_from_session);
    return UNITY_END();
}
