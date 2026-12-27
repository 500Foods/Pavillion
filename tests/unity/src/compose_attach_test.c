#include "harness.h"
#include "pav_body.h"
#include "unity.h"

static const char k_file_mime[] =
    "From: Ann <a@b>\r\n"
    "To: you@example.test\r\n"
    "Subject: Files\r\n"
    "MIME-Version: 1.0\r\n"
    "Content-Type: multipart/mixed; boundary=bnd\r\n"
    "\r\n"
    "--bnd\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "\r\n"
    "<p>See attached</p>\r\n"
    "--bnd\r\n"
    "Content-Type: application/pdf\r\n"
    "Content-Disposition: attachment; filename=\"note.pdf\"\r\n"
    "Content-Transfer-Encoding: binary\r\n"
    "\r\n"
    "%PDF-1.4 fake\r\n"
    "--bnd--\r\n";

static const unsigned char k_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
    0x89, 0x00, 0x00, 0x00, 0x0a, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x00, 0x01, 0x00, 0x00,
    0x05, 0x00, 0x01, 0x0d, 0x0a, 0x2d, 0xb4, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae,
    0x42, 0x60, 0x82,
};

static void wait_ready(const char *id, char *path, size_t path_n, char *got, size_t got_n) {
    char sql[160];

    start_queue_account(id, path, path_n, got, got_n);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM identity WHERE ra_id='%s/a1'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM mailbox WHERE ra_id='%s/a1' AND role='drafts'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
}

static void write_png(const char *db_path, char *out, size_t out_n) {
    char dir[160];
    FILE *fp;
    const char *slash = strrchr(db_path, '/');

    TEST_ASSERT_NOT_NULL(slash);
    TEST_ASSERT_TRUE((size_t)(slash - db_path) < sizeof(dir));
    memcpy(dir, db_path, (size_t)(slash - db_path));
    dir[slash - db_path] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(out, out_n, dir, "logo.png"));
    fp = fopen(out, "wb");
    TEST_ASSERT_NOT_NULL(fp);
    TEST_ASSERT_EQUAL_INT((int)sizeof(k_png), (int)fwrite(k_png, 1, sizeof(k_png), fp));
    fclose(fp);
}

static json_t *call_obj(const char *cmd, json_t *args) {
    char *text;
    json_t *root;
    json_t *err;

    TEST_ASSERT_NOT_NULL_MESSAGE(args, cmd);
    text = json_dumps(args, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL_MESSAGE(text, cmd);
    root = call_reply(cmd, text);
    free(text);
    json_decref(args);
    if (!json_is_true(json_object_get(root, "ok"))) {
        err = json_object_get(root, "error");
        TEST_FAIL_MESSAGE(err != NULL ? json_dumps(err, JSON_COMPACT) : cmd);
    }
    return root;
}

static json_t *obj_ss(const char *k1, const char *v1, const char *k2, const char *v2) {
    json_t *args = json_object();

    TEST_ASSERT_NOT_NULL(args);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, k1, json_string(v1)));
    if (k2 != NULL) {
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, k2, json_string(v2)));
    }
    return args;
}

void test_build_multipart_related_with_cid(void) {
    char path[160];
    char got[192];
    char png[192];
    json_t *root;
    json_t *draft;
    json_t *atts;
    json_t *one;
    char id[80];
    const char *hash;
    char cid[96];
    char ra[80];
    char html[320];
    PavMimeDoc doc;
    int found = 0;
    int i;

    wait_ready("datt", path, sizeof(path), got, sizeof(got));
    write_png(path, png, sizeof(png));
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    draft = json_object_get(root, "data");
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(draft, "id")));
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(draft, "raId")));
    snprintf(id, sizeof(id), "%s", json_string_value(json_object_get(draft, "id")));
    snprintf(ra, sizeof(ra), "%s", json_string_value(json_object_get(draft, "raId")));
    {
        json_t *args = json_object();

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "draftId", json_string(id)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "path", json_string(png)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "inline", json_true()));
        json_decref(root);
        root = call_obj("draft.attach", args);
    }
    draft = json_object_get(root, "data");
    atts = json_object_get(draft, "attachments");
    TEST_ASSERT_TRUE(json_is_array(atts));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(atts));
    one = json_array_get(atts, 0);
    hash = json_string_value(json_object_get(one, "hash"));
    TEST_ASSERT_NOT_NULL(hash);
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(one, "cid")));
    snprintf(cid, sizeof(cid), "%s", json_string_value(json_object_get(one, "cid")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(one, "inline")));
    snprintf(html, sizeof(html), "<p>Logo</p><img src=\"pav-blob://localhost/%s/%s\" alt=\"\">", ra, hash);
    {
        json_decref(root);
        root = call_obj("draft.save", obj_ss("id", id, "html", html));
    }
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(json_object_get(root, "data"), "html")), "cid:"));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(json_object_get(root, "data"), "html")), cid));
    {
        json_decref(root);
        root = call_obj("draft.mime", obj_ss("id", id, NULL, NULL));
    }
    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(json_string_value(json_object_get(json_object_get(root, "data"), "path")),
                                                &doc));
    TEST_ASSERT_NOT_NULL(doc.html);
    TEST_ASSERT_NOT_NULL(strstr(doc.html, cid));
    TEST_ASSERT_TRUE(doc.part_n >= 1);
    for (i = 0; i < doc.part_n; i++) {
        if (doc.parts[i].cid != NULL && strcmp(doc.parts[i].cid, cid) == 0) {
            found = 1;
            TEST_ASSERT_EQUAL_STRING("inline", doc.parts[i].disposition);
        }
    }
    TEST_ASSERT_TRUE(found);
    pav_mime_free(&doc);
    json_decref(root);
    remove_fixture_account("datt");
}

void test_signature_cid_roundtrip(void) {
    char path[160];
    char got[192];
    char png[192];
    json_t *root;
    json_t *idents;
    json_t *ident;
    json_t *parts;
    char sig_id[80];
    char cid[96];
    char draft_id[80];
    char html[256];
    PavMimeDoc doc;
    int found = 0;
    int i;

    wait_ready("dsig", path, sizeof(path), got, sizeof(got));
    write_png(path, png, sizeof(png));
    root = call_reply("identity.list", "{\"accountId\":\"dsig\"}");
    assert_ok(root);
    idents = json_object_get(json_object_get(root, "data"), "identities");
    TEST_ASSERT_TRUE(json_array_size(idents) >= 1);
    ident = NULL;
    {
        size_t n;

        for (n = 0; n < json_array_size(idents); n++) {
            json_t *row = json_array_get(idents, n);
            const char *ra = json_string_value(json_object_get(row, "raId"));

            if (ra != NULL && strcmp(ra, "dsig/a1") == 0) {
                ident = row;
                break;
            }
        }
    }
    TEST_ASSERT_NOT_NULL(ident);
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(ident, "id")));
    {
        json_t *args = json_object();

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "name", json_string("Logo")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "html", json_string("<p>Sign</p>")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "attachPath", json_string(png)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "attachInline", json_true()));
        json_decref(root);
        root = call_obj("signature.set", args);
    }
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    snprintf(sig_id, sizeof(sig_id), "%s", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    parts = json_deep_copy(json_object_get(json_object_get(root, "data"), "parts"));
    TEST_ASSERT_TRUE(json_is_array(parts) && json_array_size(parts) == 1);
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(json_array_get(parts, 0), "cid")));
    snprintf(cid, sizeof(cid), "%s", json_string_value(json_object_get(json_array_get(parts, 0), "cid")));
    snprintf(html, sizeof(html), "<p>Sign</p><img src=\"cid:%s\" alt=\"\">", cid);
    {
        json_t *args = json_object();

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "id", json_string(sig_id)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "name", json_string("Logo")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "html", json_string(html)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "parts", json_deep_copy(parts)));
        json_decref(root);
        root = call_obj("signature.set", args);
    }
    json_decref(root);
    {
        json_t *args = json_object();

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "accountId", json_string("dsig")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "raId", json_string("dsig/a1")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "signatureId", json_string(sig_id)));
        root = call_obj("signature.set", args);
    }
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"new\"}");
    assert_ok(root);
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    snprintf(draft_id, sizeof(draft_id), "%s", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    TEST_ASSERT_NOT_NULL(strstr(json_string_value(json_object_get(json_object_get(root, "data"), "html")), cid));
    {
        json_decref(root);
        root = call_obj("draft.mime", obj_ss("id", draft_id, NULL, NULL));
    }
    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(json_string_value(json_object_get(json_object_get(root, "data"), "path")),
                                                &doc));
    TEST_ASSERT_NOT_NULL(doc.html);
    TEST_ASSERT_NOT_NULL(strstr(doc.html, cid));
    for (i = 0; i < doc.part_n; i++) {
        if (doc.parts[i].cid != NULL && strcmp(doc.parts[i].cid, cid) == 0) {
            found = 1;
        }
    }
    TEST_ASSERT_TRUE(found);
    pav_mime_free(&doc);
    json_decref(parts);
    json_decref(root);
    {
        json_t *args = json_object();
        json_t *listed;
        json_t *sigs;
        json_t *row = NULL;
        size_t n;

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "id", json_string(sig_id)));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "name", json_string("Logo")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "group", json_string("Work")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "html", json_string(html)));
        root = call_obj("signature.set", args);
        TEST_ASSERT_EQUAL_STRING("Work", json_string_value(json_object_get(json_object_get(root, "data"), "group")));
        json_decref(root);
        listed = call_reply("signature.list", "{}");
        assert_ok(listed);
        sigs = json_object_get(json_object_get(listed, "data"), "signatures");
        for (n = 0; n < json_array_size(sigs); n++) {
            json_t *item = json_array_get(sigs, n);
            const char *rid = json_string_value(json_object_get(item, "id"));

            if (rid != NULL && strcmp(rid, sig_id) == 0) {
                row = item;
                break;
            }
        }
        TEST_ASSERT_NOT_NULL(row);
        TEST_ASSERT_EQUAL_STRING("Work", json_string_value(json_object_get(row, "group")));
        json_decref(listed);
    }
    remove_fixture_account("dsig");
}

static json_t *draft_atts(json_t *root) {
    return json_object_get(json_object_get(root, "data"), "attachments");
}

static const char *draft_quote(json_t *root) {
    return json_string_value(json_object_get(json_object_get(root, "data"), "quoteHtml"));
}

static int att_has_cid(json_t *atts, const char *cid) {
    size_t i;

    if (!json_is_array(atts) || cid == NULL) {
        return 0;
    }
    for (i = 0; i < json_array_size(atts); i++) {
        json_t *row = json_array_get(atts, i);
        const char *have = json_string_value(json_object_get(row, "cid"));

        if (have != NULL && strcmp(have, cid) == 0 && json_is_true(json_object_get(row, "inline"))) {
            return 1;
        }
    }
    return 0;
}

static int att_has_file(json_t *atts, const char *name) {
    size_t i;

    if (!json_is_array(atts) || name == NULL) {
        return 0;
    }
    for (i = 0; i < json_array_size(atts); i++) {
        json_t *row = json_array_get(atts, i);
        const char *have = json_string_value(json_object_get(row, "name"));

        if (have != NULL && strcmp(have, name) == 0 && !json_is_true(json_object_get(row, "inline"))) {
            return 1;
        }
    }
    return 0;
}

void test_reply_forward_copy_cid(void) {
    char path[160];
    char got[192];
    char sql[160];
    char args[160];
    json_t *root;

    start_email_account("drcid", "?emails=1&cid=1", path, sizeof(path));
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='drcid/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drcid", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM identity WHERE ra_id='drcid/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drcid", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM mailbox WHERE ra_id='drcid/a1' AND role='drafts'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drcid", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM account_state WHERE account_id='drcid' AND state='idle'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drcid", got, sizeof(got)), got);
    root = call_reply("message.get", "{\"id\":\"msg:drcid/a1:e0\"}");
    assert_ok(root);
    json_decref(root);
    snprintf(args, sizeof(args), "{\"mode\":\"reply\",\"sourceId\":\"msg:drcid/a1:e0\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    TEST_ASSERT_NOT_NULL(draft_quote(root));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "cid:logo@pavillion.test"));
    TEST_ASSERT_NULL(strstr(draft_quote(root), "pav-cid:"));
    TEST_ASSERT_NULL(strstr(draft_quote(root), "<blockquote"));
    TEST_ASSERT_NULL(strstr(draft_quote(root), "</p><html"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "data-pav-quote-light"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "color-scheme:light"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "html,body{color:#000;background:#fff}"));
    TEST_ASSERT_TRUE(att_has_cid(draft_atts(root), "logo@pavillion.test"));
    json_decref(root);
    snprintf(args, sizeof(args), "{\"mode\":\"forward\",\"sourceId\":\"msg:drcid/a1:e0\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "cid:logo@pavillion.test"));
    TEST_ASSERT_NULL(strstr(draft_quote(root), "</p><html"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "data-pav-quote-light"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "color-scheme:light"));
    TEST_ASSERT_TRUE(att_has_cid(draft_atts(root), "logo@pavillion.test"));
    json_decref(root);
    remove_fixture_account("drcid");
}

void test_pictured_quote_mime_keeps_light(void) {
    char path[160];
    char got[192];
    char sql[160];
    char args[160];
    json_t *root;
    const char *id;
    PavMimeDoc doc;

    start_email_account("dqlit", "?emails=1&cid=1", path, sizeof(path));
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='dqlit/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "dqlit", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM identity WHERE ra_id='dqlit/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "dqlit", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM mailbox WHERE ra_id='dqlit/a1' AND role='drafts'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "dqlit", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM account_state WHERE account_id='dqlit' AND state='idle'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "dqlit", got, sizeof(got)), got);
    root = call_reply("message.get", "{\"id\":\"msg:dqlit/a1:e0\"}");
    assert_ok(root);
    json_decref(root);
    snprintf(args, sizeof(args), "{\"mode\":\"forward\",\"sourceId\":\"msg:dqlit/a1:e0\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    id = json_string_value(json_object_get(json_object_get(root, "data"), "id"));
    TEST_ASSERT_NOT_NULL(id);
    snprintf(args, sizeof(args), "{\"id\":\"%s\"}", id);
    json_decref(root);
    root = call_reply("draft.mime", args);
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(json_string_value(json_object_get(json_object_get(root, "data"), "path")),
                                                &doc));
    TEST_ASSERT_NOT_NULL(doc.html);
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "data-pav-quote-light"));
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "color-scheme:light"));
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "html,body{color:#000;background:#fff}"));
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "cid:logo@pavillion.test"));
    pav_mime_free(&doc);
    json_decref(root);
    remove_fixture_account("dqlit");
}

void test_reply_signature_above_quote(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *idents;
    json_t *ident;
    const char *html;
    const char *sig;
    const char *wrote;
    const char *fwd;
    size_t n;

    wait_ready("dsab", path, sizeof(path), got, sizeof(got));
    root = call_reply("identity.list", "{\"accountId\":\"dsab\"}");
    assert_ok(root);
    idents = json_object_get(json_object_get(root, "data"), "identities");
    TEST_ASSERT_TRUE(json_array_size(idents) >= 1);
    ident = NULL;
    for (n = 0; n < json_array_size(idents); n++) {
        json_t *row = json_array_get(idents, n);
        const char *ra = json_string_value(json_object_get(row, "raId"));

        if (ra != NULL && strcmp(ra, "dsab/a1") == 0) {
            ident = row;
            break;
        }
    }
    TEST_ASSERT_NOT_NULL(ident);
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(ident, "id")));
    {
        json_t *args = json_object();

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "name", json_string("Work")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "html", json_string("<p>SignOff</p>")));
        json_decref(root);
        root = call_obj("signature.set", args);
    }
    TEST_ASSERT_NOT_NULL(json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    {
        json_t *args = json_object();
        const char *sig_id = json_string_value(json_object_get(json_object_get(root, "data"), "id"));

        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "accountId", json_string("dsab")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "raId", json_string("dsab/a1")));
        TEST_ASSERT_EQUAL_INT(0, json_object_set_new(args, "signatureId", json_string(sig_id)));
        json_decref(root);
        root = call_obj("signature.set", args);
    }
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:dsab/a1:e1\"}");
    assert_ok(root);
    html = json_string_value(json_object_get(json_object_get(root, "data"), "html"));
    TEST_ASSERT_NOT_NULL(html);
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_object_get(root, "data"), "quoteHtml")));
    TEST_ASSERT_NULL(strstr(html, "data-pav-quote-light"));
    sig = strstr(html, "pav-signature");
    wrote = strstr(html, "wrote:");
    TEST_ASSERT_NOT_NULL(sig);
    TEST_ASSERT_NOT_NULL(wrote);
    TEST_ASSERT_TRUE(sig < wrote);
    TEST_ASSERT_NOT_NULL(strstr(html, "<blockquote"));
    TEST_ASSERT_TRUE(wrote < strstr(html, "<blockquote"));
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"forward\",\"sourceId\":\"msg:dsab/a1:e1\"}");
    assert_ok(root);
    html = json_string_value(json_object_get(json_object_get(root, "data"), "html"));
    TEST_ASSERT_NOT_NULL(html);
    sig = strstr(html, "pav-signature");
    fwd = strstr(html, "---------- Forwarded message ----------");
    TEST_ASSERT_NOT_NULL(sig);
    TEST_ASSERT_NOT_NULL(fwd);
    TEST_ASSERT_TRUE(sig < fwd);
    TEST_ASSERT_NOT_NULL(strstr(html, "<p>---------- Forwarded message ----------</p>"));
    json_decref(root);
    remove_fixture_account("dsab");
}

void test_reply_forward_copy_files(void) {
    char path[160];
    char got[192];
    char args[160];
    json_t *root;
    int rowid;

    wait_ready("drfil", path, sizeof(path), got, sizeof(got));
    root = call_reply("message.get", "{\"id\":\"msg:drfil/a1:e1\"}");
    assert_ok(root);
    json_decref(root);
    rowid = scalar_int(path, "SELECT rowid FROM email WHERE ra_id='drfil/a1' AND id='e1'");
    TEST_ASSERT_TRUE(rowid > 0);
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(rowid, "drfil/a1", k_file_mime, strlen(k_file_mime)));
    snprintf(args, sizeof(args), "{\"mode\":\"reply\",\"sourceId\":\"msg:drfil/a1:e1\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    TEST_ASSERT_TRUE(att_has_file(draft_atts(root), "note.pdf"));
    json_decref(root);
    snprintf(args, sizeof(args), "{\"mode\":\"forward\",\"sourceId\":\"msg:drfil/a1:e1\"}");
    root = call_reply("draft.new", args);
    assert_ok(root);
    TEST_ASSERT_TRUE(att_has_file(draft_atts(root), "note.pdf"));
    json_decref(root);
    remove_fixture_account("drfil");
}

void test_reply_fetches_remote_picture(void) {
    char path[160];
    char got[192];
    char sql[160];
    json_t *root;
    json_t *atts;
    size_t i;
    int saw = 0;

    start_email_account("drrem", "?emails=1&remote=1", path, sizeof(path));
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='drrem/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drrem", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM identity WHERE ra_id='drrem/a1'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drrem", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM mailbox WHERE ra_id='drrem/a1' AND role='drafts'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drrem", got, sizeof(got)), got);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM account_state WHERE account_id='drrem' AND state='idle'");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "drrem", got, sizeof(got)), got);
    root = call_reply("message.get", "{\"id\":\"msg:drrem/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("draft.new", "{\"mode\":\"reply\",\"sourceId\":\"msg:drrem/a1:e0\"}");
    assert_ok(root);
    TEST_ASSERT_NOT_NULL(draft_quote(root));
    TEST_ASSERT_NULL(strstr(draft_quote(root), "/img/pixel.png"));
    TEST_ASSERT_NOT_NULL(strstr(draft_quote(root), "cid:pav-"));
    atts = draft_atts(root);
    TEST_ASSERT_TRUE(json_is_array(atts));
    for (i = 0; i < json_array_size(atts); i++) {
        json_t *row = json_array_get(atts, i);
        const char *cid = json_string_value(json_object_get(row, "cid"));

        if (cid != NULL && strncmp(cid, "pav-", 4) == 0 && json_is_true(json_object_get(row, "inline"))) {
            saw = 1;
        }
    }
    TEST_ASSERT_TRUE(saw);
    json_decref(root);
    remove_fixture_account("drrem");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_build_multipart_related_with_cid);
    RUN_TEST(test_signature_cid_roundtrip);
    RUN_TEST(test_reply_signature_above_quote);
    RUN_TEST(test_reply_forward_copy_cid);
    RUN_TEST(test_pictured_quote_mime_keeps_light);
    RUN_TEST(test_reply_forward_copy_files);
    RUN_TEST(test_reply_fetches_remote_picture);
    return UNITY_END();
}
