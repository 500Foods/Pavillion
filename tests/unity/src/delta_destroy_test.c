#include "harness.h"
#include "unity.h"


/* A destroyed message drops an unshared blob and keeps one another message still names. */
void test_delta_destroy_removes_blobs(void) {
    char path[160];
    char got[192];
    char body[160];
    char sql[384];
    FILE *f;
    int n;
    static const char overlay[] =
        "{\"emailState\":\"em-2\",\"threadState\":\"th-2\",\"destroy\":[\"e0\",\"e1\"],"
        "\"update\":{\"e3\":{\"blobId\":\"b1\"}}}";

    start_email_account("dblob", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='dblob/a1'", 4, "dblob",
                                                 got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='dblob' AND state='idle'", 1, "dblob", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("dblob/a1", "b0", "blob-b0", 7));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("dblob/a1", "b1", "blob-b1", 7));
    n = snprintf(body, sizeof(body), "%s/e0-body.txt", g_cfg_dir);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    write_text(body, "plain");
    n = snprintf(sql, sizeof(sql),
                 "INSERT INTO body_cache (email_rowid, text_plain_path) "
                 "SELECT rowid, '%s' FROM email WHERE ra_id='dblob/a1' AND id='e0'",
                 body);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_TRUE(exec_sql(path, sql) >= 1);
    write_email_delta( overlay);
    sync_one("dblob");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='dblob/a1'", 2, "dblob",
                                                 got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='dblob' AND state='idle'", 1, "dblob", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_exists("dblob/a1", "b0"));
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("dblob/a1", "b1"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM email WHERE ra_id='dblob/a1' AND id='e3' AND blob_id='b1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email_fts WHERE email_fts MATCH '\"Hello 0\"'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM email_fts WHERE email_fts MATCH '\"Hello 3\"'"));
    f = fopen(body, "rb");
    TEST_ASSERT_NULL(f);
    if (f != NULL) {
        fclose(f);
    }
    clear_email_overlay();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_delta_destroy_removes_blobs);
    return UNITY_END();
}
