#include "harness.h"
#include "unity.h"


void test_message_get_cid_from_fixture(void) {
    char path[160];
    char got[192];
    char sql[192];
    json_t *root;
    json_t *data;
    PavBytes image;
    int rowid;
    FILE *blob;

    start_email_account("bcid", "?emails=1&cid=1", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, wait_count(path, "SELECT count(*) FROM account_state WHERE account_id='bcid' AND state='idle'", 1, "bcid",
                      got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM attachment WHERE cid IS NOT NULL AND cid != ''"));
    root = call_reply("message.get", "{\"id\":\"msg:bcid/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(data, "attachments")));
    json_decref(root);

    rowid = scalar_int(path, "SELECT rowid FROM email WHERE id='e0'");
    TEST_ASSERT_TRUE(rowid > 0);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM attachment WHERE cid='logo@pavillion.test' AND "
                                              "blob_id IS NOT NULL AND blob_id != ''"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT store_version FROM body_cache"));
    snprintf(sql, sizeof(sql),
             "{\"scheme\":\"pav-cid\",\"url\":\"pav-cid://%d/logo%%40pavillion.test\",\"method\":\"GET\"}", rowid);
    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(sql, &image));
    TEST_ASSERT_EQUAL_INT(200, image.status);
    TEST_ASSERT_TRUE(image.body_len > 8);
    TEST_ASSERT_EQUAL_UINT8(0x89, ((unsigned char *)image.body)[0]);
    pavillion_free(image.headers_json);
    pavillion_free(image.body);

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)"UPDATE body_cache SET sanitizer_version = 9;"),
                                  g_sql_err);
    {
        char blob_path[512];

        fixture_run_file(blob_path, sizeof(blob_path), "blobs/b0");
        blob = fopen(blob_path, "wb");
    }
    TEST_ASSERT_NOT_NULL(blob);
    fputs("From: Ann <ann@example.com>\r\n"
          "To: Andrew <andrew@test-a.local>\r\n"
          "Subject: Hello 0\r\n"
          "MIME-Version: 1.0\r\n"
          "Content-Type: multipart/related; boundary=\"rel\"\r\n"
          "\r\n"
          "--rel\r\n"
          "Content-Type: multipart/alternative; boundary=\"alt\"\r\n"
          "\r\n"
          "--alt\r\n"
          "Content-Type: text/plain; charset=utf-8\r\n"
          "\r\n"
          "Sign off\r\n"
          "--alt\r\n"
          "Content-Type: text/html; charset=utf-8\r\n"
          "\r\n"
          "<p>Sign off <img src=\"cid:logo@pavillion.test\"></p>\r\n"
          "--alt--\r\n"
          "--rel\r\n"
          "Content-Type: image/gif; name=\"logo.gif\"\r\n"
          "Content-Transfer-Encoding: base64\r\n"
          "Content-Disposition: inline; filename=\"logo.gif\"\r\n"
          "Content-ID: <logo@pavillion.test>\r\n"
          "\r\n"
          "R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7\r\n"
          "--rel--\r\n",
          blob);
    fclose(blob);

    root = call_reply("message.get", "{\"id\":\"msg:bcid/a1:e0\",\"allowRemote\":false}");
    assert_ok(root);
    json_decref(root);
    snprintf(sql, sizeof(sql),
             "{\"scheme\":\"pav-cid\",\"url\":\"pav-cid://%d/logo%%40pavillion.test\",\"method\":\"GET\"}", rowid);
    memset(&image, 0, sizeof(image));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(sql, &image));
    TEST_ASSERT_EQUAL_INT(200, image.status);
    TEST_ASSERT_TRUE(image.body_len > 6);
    TEST_ASSERT_EQUAL_UINT8('G', ((unsigned char *)image.body)[0]);
    TEST_ASSERT_EQUAL_UINT8('I', ((unsigned char *)image.body)[1]);
    TEST_ASSERT_EQUAL_UINT8('F', ((unsigned char *)image.body)[2]);
    pavillion_free(image.headers_json);
    pavillion_free(image.body);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_get_cid_from_fixture);
    return UNITY_END();
}
