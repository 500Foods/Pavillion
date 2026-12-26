#include "harness.h"
#include "unity.h"


void test_mime_plain(void) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path("tests/corpus/plain.eml", &doc));
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "Hello plain"));
    TEST_ASSERT_EQUAL_INT(0, doc.part_n);
    TEST_ASSERT_NOT_NULL(strstr(doc.list_id, "list.example"));
    TEST_ASSERT_NOT_NULL(strstr(doc.auth_summary, "dkim=pass"));
    pav_mime_free(&doc);
}


void test_mime_alternative(void) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path("tests/corpus/alternative.eml", &doc));
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "Alpha plain"));
    TEST_ASSERT_NOT_NULL(doc.html);
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "Alpha html"));
    TEST_ASSERT_EQUAL_INT(0, doc.part_n);
    pav_mime_free(&doc);
}


void test_mime_newsletter(void) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path("tests/corpus/newsletter.eml", &doc));
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "News plain"));
    TEST_ASSERT_NOT_NULL(doc.html);
    TEST_ASSERT_NOT_NULL(strstr(doc.html, "example.test/a.png"));
    TEST_ASSERT_EQUAL_INT(0, doc.part_n);
    pav_mime_free(&doc);
}


void test_mime_cid_signature(void) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path("tests/corpus/cid-signature.eml", &doc));
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "Sign off"));
    TEST_ASSERT_EQUAL_INT(1, doc.part_n);
    TEST_ASSERT_EQUAL_STRING("2", doc.parts[0].part_id);
    TEST_ASSERT_EQUAL_STRING("image/png", doc.parts[0].mime);
    TEST_ASSERT_EQUAL_STRING("logo@pavillion.test", doc.parts[0].cid);
    TEST_ASSERT_EQUAL_STRING("inline", doc.parts[0].disposition);
    TEST_ASSERT_TRUE(doc.parts[0].size > 0);
    TEST_ASSERT_NOT_NULL(doc.parts[0].path);
    TEST_ASSERT_TRUE(doc.parts[0].bytes_n > 8);
    {
        FILE *fp = fopen(doc.parts[0].path, "rb");
        unsigned char head[2];

        TEST_ASSERT_NOT_NULL(fp);
        TEST_ASSERT_EQUAL_INT(2, (int)fread(head, 1, 2, fp));
        fclose(fp);
        TEST_ASSERT_EQUAL_UINT8(0x89, head[0]);
        TEST_ASSERT_EQUAL_UINT8('P', head[1]);
    }
    pav_mime_free(&doc);
}


void test_mime_malformed(void) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path("tests/corpus/malformed.eml", &doc));
    TEST_ASSERT_NOT_NULL(doc.text);
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "hello"));
    pav_mime_free(&doc);
}


void test_mime_iso_8859_1(void) {
    assert_mime_file("tests/corpus/iso-8859-1.eml", "caf\xc3\xa9", 0);
}


void test_mime_windows_1252(void) {
    assert_mime_file("tests/corpus/windows-1252.eml", "price \xe2\x82\xac", 0);
}


void test_mime_shift_jis(void) {
    assert_mime_file("tests/corpus/shift-jis.eml", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", 0);
}


void test_mime_missing_charset(void) {
    assert_mime_file("tests/corpus/missing-charset.eml", "caf\xef\xbf\xbd", 0);
}


void test_mime_huge_attachment(void) {
    char path[256];
    FILE *fp;
    PavMimeDoc doc;
    char block[4096];
    size_t i;
    const size_t bytes = 8u * 1024u * 1024u;
    int n;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    n = snprintf(path, sizeof(path), "%s/huge.eml", g_cfg_dir);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(path));
    fp = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(fp);
    fputs("From: Ann <a@b>\r\n"
          "Subject: Pavillion corpus huge\r\n"
          "MIME-Version: 1.0\r\n"
          "Content-Type: multipart/mixed; boundary=\"huge\"\r\n"
          "\r\n"
          "--huge\r\n"
          "Content-Type: text/plain; charset=utf-8\r\n"
          "\r\n"
          "short\r\n"
          "--huge\r\n"
          "Content-Type: application/octet-stream\r\n"
          "Content-Transfer-Encoding: binary\r\n"
          "Content-Disposition: attachment; filename=\"big.bin\"\r\n"
          "\r\n",
          fp);
    memset(block, 'A', sizeof(block));
    for (i = 0; i < bytes / sizeof(block); i++) {
        TEST_ASSERT_EQUAL_INT(sizeof(block), fwrite(block, 1, sizeof(block), fp));
    }
    fputs("\r\n--huge--\r\n", fp);
    TEST_ASSERT_EQUAL_INT(0, fclose(fp));
    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(path, &doc));
    TEST_ASSERT_NOT_NULL(strstr(doc.text, "short"));
    TEST_ASSERT_EQUAL_INT(1, doc.part_n);
    TEST_ASSERT_EQUAL_INT64((int64_t)bytes, doc.parts[0].size);
    TEST_ASSERT_NOT_NULL(doc.parts[0].path);
    TEST_ASSERT_EQUAL_INT64((int64_t)bytes, pav_file_size(doc.parts[0].path));
    pav_mime_free(&doc);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_mime_plain);
    RUN_TEST(test_mime_alternative);
    RUN_TEST(test_mime_newsletter);
    RUN_TEST(test_mime_cid_signature);
    RUN_TEST(test_mime_malformed);
    RUN_TEST(test_mime_iso_8859_1);
    RUN_TEST(test_mime_windows_1252);
    RUN_TEST(test_mime_shift_jis);
    RUN_TEST(test_mime_missing_charset);
    RUN_TEST(test_mime_huge_attachment);
    return UNITY_END();
}
