#include "harness.h"
#include "unity.h"


void test_query_parse_all_keys(void) {
    PavQuery *query = NULL;
    char err[128];
    char *long_query;
    const char *text = "from:ann to:bob cc:cara subject:hi has:attachment is:unread is:flagged is:answered "
                       "before:2026-10-01 after:2026-09-01 in:Inbox account:001 \"exact phrase\" bare -secret";

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse(text, &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(1, pav_query_groups(query));
    TEST_ASSERT_EQUAL_INT(7, pav_query_terms(query, 0));
    assert_term(query, 0, PAV_Q_FROM, 0, "ann");
    assert_term(query, 1, PAV_Q_TO, 0, "bob");
    assert_term(query, 2, PAV_Q_CC, 0, "cara");
    assert_term(query, 3, PAV_Q_SUBJECT, 0, "hi");
    assert_term(query, 4, PAV_Q_PHRASE, 0, "exact phrase");
    assert_term(query, 5, PAV_Q_WORD, 0, "bare");
    assert_term(query, 6, PAV_Q_WORD, 1, "secret");
    TEST_ASSERT_EQUAL_INT(1, pav_query_attachment(query));
    TEST_ASSERT_EQUAL_INT(0, pav_query_seen(query));
    TEST_ASSERT_EQUAL_INT(1, pav_query_flagged(query));
    TEST_ASSERT_EQUAL_INT(1, pav_query_answered(query));
    TEST_ASSERT_EQUAL_STRING("2026-10-01", pav_query_before_day(query));
    TEST_ASSERT_EQUAL_STRING("2026-09-01", pav_query_after_day(query));
    TEST_ASSERT_EQUAL_STRING("Inbox", pav_query_mailbox(query));
    TEST_ASSERT_EQUAL_STRING("001", pav_query_account(query));
    pav_query_free(query);

    query = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse("is:read is:unread", &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(2, pav_query_seen(query));
    pav_query_free(query);

    query = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse("foo:bar", &query, err, sizeof(err)));
    assert_term(query, 0, PAV_Q_WORD, 0, "foo:bar");
    pav_query_free(query);

    query = NULL;
    TEST_ASSERT_EQUAL_INT(-1, pav_query_parse("before:2026-02-31", &query, err, sizeof(err)));
    TEST_ASSERT_NULL(query);
    TEST_ASSERT_EQUAL_INT(-1, pav_query_parse("", &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, pav_query_parse(NULL, &query, err, sizeof(err)));
    long_query = malloc((size_t)PAV_QUERY_MAX + 2);
    TEST_ASSERT_NOT_NULL(long_query);
    memset(long_query, 'a', (size_t)PAV_QUERY_MAX + 1);
    long_query[PAV_QUERY_MAX + 1] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pav_query_parse(long_query, &query, err, sizeof(err)));
    free(long_query);
}


void test_query_negation_and_or(void) {
    assert_fts("hello -world", "( \"hello\" NOT \"world\" )", NULL);
    assert_fts("hello OR world", "( \"hello\" ) OR ( \"world\" )", NULL);
    assert_fts("from:ann subject:hi -secret", "( from_text : \"ann\" subject : \"hi\" NOT \"secret\" )", NULL);
    assert_fts("-secret", NULL, "\"secret\"");
    assert_fts("from:ann -from:bob", "( from_text : \"ann\" NOT from_text : \"bob\" )", NULL);
    assert_fts("cats OR dogs", "( \"cats\" ) OR ( \"dogs\" )", NULL);
    assert_fts("hello OR -world", NULL, NULL);
    assert_fts("-hello OR -world", NULL, NULL);
    assert_fts("-hello -world", NULL, "\"hello\" OR \"world\"");
}


void test_query_dates_local_day(void) {
    int64_t ms = 0;

    assert_midnight("America/Vancouver", 2026, 10, 1, 7);
    assert_midnight("America/Vancouver", 2026, 9, 1, 7);
    assert_midnight("America/Vancouver", 2026, 1, 15, 8);
    assert_midnight("America/Vancouver", 2026, 3, 8, 8);
    assert_midnight("America/Vancouver", 2026, 3, 9, 7);
    assert_midnight("America/Vancouver", 2026, 11, 1, 7);
    assert_midnight("America/Vancouver", 2026, 11, 2, 8);
    assert_midnight(NULL, 2026, 10, 1, 7);
    assert_midnight("UTC", 2026, 1, 1, 0);
    TEST_ASSERT_EQUAL_INT(-1, pav_local_day_utc_ms("America/Vancouver", 2026, 2, 31, &ms));
    TEST_ASSERT_EQUAL_INT(-1, pav_local_day_utc_ms("Not/AZone", 2026, 1, 1, &ms));
}


void test_query_to_jmap_filter(void) {
    PavQuery *query = NULL;
    json_t *got = NULL;
    json_t *expect = NULL;
    json_error_t jerr;
    char err[128];
    char *dump;
    const char *expect_text =
        "{\"operator\":\"AND\",\"conditions\":["
        "{\"operator\":\"AND\",\"conditions\":["
        "{\"from\":\"ann\"},{\"subject\":\"hi\"},"
        "{\"operator\":\"NOT\",\"conditions\":[{\"text\":\"secret\"}]}]},"
        "{\"hasAttachment\":true},{\"notKeyword\":\"$seen\"},"
        "{\"before\":\"2026-10-01T07:00:00Z\"},{\"after\":\"2026-09-01T07:00:00Z\"},"
        "{\"inMailbox\":\"Inbox\"}]}";

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse("from:ann subject:hi -secret has:attachment is:unread "
                                             "before:2026-10-01 after:2026-09-01 in:Inbox account:001",
                                             &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pav_query_jmap(query, "America/Vancouver", &got, err, sizeof(err)));
    expect = json_loads(expect_text, 0, &jerr);
    TEST_ASSERT_NOT_NULL_MESSAGE(expect, jerr.text);
    TEST_ASSERT_TRUE(json_equal(expect, got));
    dump = json_dumps(got, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL(dump);
    TEST_ASSERT_NULL(strstr(dump, "account"));
    free(dump);
    json_decref(expect);
    json_decref(got);
    pav_query_free(query);

    query = NULL;
    got = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse("cc:bob", &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pav_query_jmap(query, "America/Vancouver", &got, err, sizeof(err)));
    expect = json_loads("{\"cc\":\"bob\"}", 0, &jerr);
    TEST_ASSERT_TRUE(json_equal(expect, got));
    json_decref(expect);
    json_decref(got);
    pav_query_free(query);
}


void test_fts_body_reinsert(void) {
    BodySetJob job;
    char html_path[256];
    char *html_text = NULL;
    char *raw;
    const char *second = "From: Ann <a@b>\nSubject: other\nMIME-Version: 1.0\n"
                         "Content-Type: text/plain; charset=utf-8\n\nzetaunique\n";
    json_t *root;
    const char *sql = "INSERT INTO account_state (account_id) VALUES ('q1');"
                      "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('q1/a', 'q1', 'a');"
                      "INSERT INTO email (rowid, ra_id, id, subject, from_json, to_json, cc_json, received_at, seen, "
                      "body_state) VALUES "
                      "(1, 'q1/a', 'e1', 'subj', '[]', '[]', '[]', 1, 0, 'none'),"
                      "(2, 'q1/a', 'e2', 'keep', '[]', '[]', '[]', 2, 0, 'none');"
                      "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES "
                      "(1, 'subj', '', '', ''), (2, 'keep', '', '', '');";

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);
    job.rowid = 1;
    job.old_body = "";
    job.new_body = "alpha";
    TEST_ASSERT_EQUAL_INT(0, pav_db_call(set_body_job, &job));
    TEST_ASSERT_EQUAL_INT(1, fts_count("alpha"));
    TEST_ASSERT_EQUAL_INT(0, fts_count("beta"));
    job.old_body = "alpha";
    job.new_body = "beta";
    TEST_ASSERT_EQUAL_INT(0, pav_db_call(set_body_job, &job));
    TEST_ASSERT_EQUAL_INT(0, fts_count("alpha"));
    TEST_ASSERT_EQUAL_INT(1, fts_count("beta"));

    snprintf(html_path, sizeof(html_path), "%s/body.html", g_cfg_dir);
    {
        FILE *f = fopen(html_path, "wb");
        const char *html =
            "<html><body><p>VisibleBody</p><script>NotInIndex</script><svg>SvgSecret</svg></body></html>";

        TEST_ASSERT_NOT_NULL(f);
        TEST_ASSERT_EQUAL_INT(strlen(html), fwrite(html, 1, strlen(html), f));
        fclose(f);
    }
    TEST_ASSERT_EQUAL_INT(0, pav_fts_body_text(NULL, html_path, &html_text));
    TEST_ASSERT_NOT_NULL(strstr(html_text, "VisibleBody"));
    TEST_ASSERT_NULL(strstr(html_text, "NotInIndex"));
    TEST_ASSERT_NULL(strstr(html_text, "SvgSecret"));
    free(html_text);

    raw = slurp("tests/corpus/plain.eml");
    TEST_ASSERT_NOT_NULL(raw);
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(2, "q1/a", raw, strlen(raw)));
    free(raw);
    root = call_reply("search.run", "{\"query\":\"Hello\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    TEST_ASSERT_EQUAL_STRING("e2", json_string_value(json_object_get(
                                       json_array_get(json_object_get(json_object_get(root, "data"), "messages"), 0),
                                       "id")));
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(2, "q1/a", second, strlen(second)));
    root = call_reply("search.run", "{\"query\":\"Hello\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"zetaunique\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);
}


/* A fetched message whose index still has the header-only empty body. */
void test_fts_remove_retries_empty_body(void) {
    char path[128];
    char sql[1024];
    int wrote;
    const char *setup = "INSERT INTO account_state (account_id) VALUES ('q1');"
                        "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('q1/a', 'q1', 'a');"
                        "INSERT INTO email (rowid, ra_id, id, subject, from_json, to_json, cc_json, received_at, seen, "
                        "body_state) VALUES (1, 'q1/a', 'e1', 'subj', '[]', '[]', '[]', 1, 0, 'fetched');"
                        "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES (1, 'subj', '', '', '');";

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    wrote = snprintf(path, sizeof(path), "%s/body.txt", g_cfg_dir);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(path));
    write_text(path, "MismatchBody\n");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)setup), g_sql_err);
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO body_cache (email_rowid, text_plain_path, html_raw_path, html_sanitized_path, "
                     "has_remote, sanitizer_version, fetched_at) VALUES (1, '%s', NULL, NULL, 0, 0, 1);",
                     path);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);
    TEST_ASSERT_EQUAL_INT(1, fts_count("subj"));
    TEST_ASSERT_EQUAL_INT(0, pav_db_call(remove_then_see_job, NULL));
    TEST_ASSERT_EQUAL_INT(0, fts_count("subj"));
    TEST_ASSERT_EQUAL_INT(0, fts_count("MismatchBody"));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_query_parse_all_keys);
    RUN_TEST(test_query_negation_and_or);
    RUN_TEST(test_query_dates_local_day);
    RUN_TEST(test_query_to_jmap_filter);
    RUN_TEST(test_fts_body_reinsert);
    RUN_TEST(test_fts_remove_retries_empty_body);
    return UNITY_END();
}
