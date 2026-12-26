#include "harness.h"
#include "unity.h"

#include <stdint.h>

int pav_posix_memory_info(PavMemoryInfo *out);

static const char k_attach_mime[] =
    "From: Ann <a@b>\r\n"
    "Subject: Files\r\n"
    "MIME-Version: 1.0\r\n"
    "Content-Type: multipart/mixed; boundary=bnd\r\n"
    "\r\n"
    "--bnd\r\n"
    "Content-Type: text/plain; charset=utf-8\r\n"
    "\r\n"
    "See attached\r\n"
    "--bnd\r\n"
    "Content-Type: application/pdf\r\n"
    "Content-Disposition: attachment; filename=\"note.pdf\"\r\n"
    "Content-Transfer-Encoding: binary\r\n"
    "\r\n"
    "%PDF-1.4 fake\r\n"
    "--bnd\r\n"
    "Content-Type: image/png\r\n"
    "Content-Disposition: attachment; filename=\"pic.png\"\r\n"
    "Content-Transfer-Encoding: binary\r\n"
    "\r\n"
    "PNGDATA\r\n"
    "--bnd--\r\n";

static const char k_embed_mime[] =
    "From: Ann <a@b>\r\n"
    "Subject: Files\r\n"
    "MIME-Version: 1.0\r\n"
    "Content-Type: multipart/mixed; boundary=bnd\r\n"
    "\r\n"
    "--bnd\r\n"
    "Content-Type: text/plain; charset=utf-8\r\n"
    "\r\n"
    "See attached\r\n"
    "--bnd\r\n"
    "Content-Type: image/png\r\n"
    "Content-Disposition: inline; filename=\"logo.png\"\r\n"
    "Content-ID: <logo@pavillion.test>\r\n"
    "Content-Transfer-Encoding: binary\r\n"
    "\r\n"
    "PNGINLINE\r\n"
    "--bnd\r\n"
    "Content-Type: application/pdf\r\n"
    "Content-Disposition: attachment; filename=\"note.pdf\"\r\n"
    "Content-Transfer-Encoding: binary\r\n"
    "\r\n"
    "%PDF-1.4 fake\r\n"
    "--bnd--\r\n";


void test_executable_warning_types(void) {
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("application/x-executable", "tool"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("application/pdf", "setup.exe"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("application/octet-stream", "run.BAT"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.cmd"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.com"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.scr"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("application/javascript", "x"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.js"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("application/java-archive", "x"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.jar"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.msi"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.sh"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.desktop"));
    TEST_ASSERT_EQUAL_INT(1, pav_attach_executable("", "x.AppImage"));
    TEST_ASSERT_EQUAL_INT(0, pav_attach_executable("application/pdf", "note.pdf"));
    TEST_ASSERT_EQUAL_INT(0, pav_attach_executable("image/png", "pic.png"));
    TEST_ASSERT_EQUAL_INT(0, pav_attach_executable("text/plain", "readme.txt"));
}


void test_attachment_open_copies_to_runtime(void) {
    json_t *root;
    json_t *data;
    json_t *parts;
    char part_id[64];
    char runtime[4096];
    char open_dir[4096];
    char dest[4096];
    const PavPlatform *platform = pav_platform();
    const char *opened;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", k_attach_mime, strlen(k_attach_mime)));

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    parts = json_object_get(data, "attachments");
    TEST_ASSERT_TRUE(json_array_size(parts) >= 1);
    {
        const char *id = json_string_value(json_object_get(json_array_get(parts, 0), "partId"));

        TEST_ASSERT_NOT_NULL(id);
        snprintf(part_id, sizeof(part_id), "%s", id);
    }
    {
        char args[512];
        char hash[80];
        char url[320];
        PavBytes page;
        const char *blob = json_string_value(json_object_get(json_array_get(parts, 0), "blobId"));

        TEST_ASSERT_NOT_NULL(blob);
        snprintf(hash, sizeof(hash), "%s", blob);
        snprintf(args, sizeof(args), "{\"messageId\":\"msg:foods/a1:e1\",\"partId\":\"%s\"}", part_id);
        json_decref(root);
        root = call_reply("attachment.open", args);
        assert_ok(root);
        json_decref(root);

        TEST_ASSERT_EQUAL_INT(0, platform->dir(PAV_DIR_RUNTIME, runtime, sizeof(runtime)));
        TEST_ASSERT_EQUAL_INT(0, pav_path_join(open_dir, sizeof(open_dir), runtime, "open"));
        TEST_ASSERT_EQUAL_INT(0, pav_path_join(dest, sizeof(dest), open_dir, "note.pdf"));
        TEST_ASSERT_TRUE(pav_exists(dest));
        opened = pav_platform_fake_opened_url();
        TEST_ASSERT_NOT_NULL(strstr(opened, "note.pdf"));

        snprintf(url, sizeof(url),
                 "{\"scheme\":\"pav-blob\",\"url\":\"http://pav-blob.localhost/foods%%2Fa1/%s\",\"method\":\"GET\"}",
                 hash);
        memset(&page, 0, sizeof(page));
        TEST_ASSERT_EQUAL_INT(0, pav_protocol(url, &page));
        TEST_ASSERT_EQUAL_INT(200, page.status);
        pavillion_free(page.headers_json);
        pavillion_free(page.body);

        memset(&page, 0, sizeof(page));
        TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://other/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\"method\":\"GET\"}",
                                              &page));
        TEST_ASSERT_EQUAL_INT(404, page.status);
        pavillion_free(page.headers_json);
        pavillion_free(page.body);
    }

    pavillion_stop();
    TEST_ASSERT_FALSE(pav_exists(open_dir));
}


void test_attachment_save_and_raw(void) {
    json_t *root;
    json_t *data;
    json_t *parts;
    char part_id[64];
    char dest[4096];
    char raw_dest[4096];
    char cache_eml[4096];
    char raw_dir[4096];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", k_attach_mime, strlen(k_attach_mime)));

    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    parts = json_object_get(data, "attachments");
    {
        const char *id = json_string_value(json_object_get(json_array_get(parts, 0), "partId"));

        TEST_ASSERT_NOT_NULL(id);
        snprintf(part_id, sizeof(part_id), "%s", id);
    }
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(dest, sizeof(dest), g_cfg_dir, "saved.pdf"));
    {
        char args[8192];

        snprintf(args, sizeof(args),
                 "{\"messageId\":\"msg:foods/a1:e1\",\"partId\":\"%s\",\"destPath\":\"%s\"}", part_id, dest);
        root = call_reply("attachment.save", args);
        assert_ok(root);
        json_decref(root);
    }
    TEST_ASSERT_TRUE(pav_exists(dest));

    root = call_reply("attachment.save", "{\"messageId\":\"msg:foods/a1:e1\",\"partId\":\"2\"}");
    assert_call_error(root, "bad_args", "destPath");
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(raw_dir, sizeof(raw_dir), g_cfg_dir, "cache"));
    TEST_ASSERT_EQUAL_INT(0, pav_platform()->mkdir_private(raw_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(raw_dir, sizeof(raw_dir), raw_dir, "default"));
    TEST_ASSERT_EQUAL_INT(0, pav_platform()->mkdir_private(raw_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(raw_dir, sizeof(raw_dir), raw_dir, "raw"));
    TEST_ASSERT_EQUAL_INT(0, pav_platform()->mkdir_private(raw_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(cache_eml, sizeof(cache_eml), raw_dir, "1.eml"));
    write_text(cache_eml, k_attach_mime);
    root = call_reply("message.raw", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING(cache_eml, json_string_value(json_object_get(data, "path")));
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(raw_dest, sizeof(raw_dest), g_cfg_dir, "saved.eml"));
    {
        char args[8192];

        snprintf(args, sizeof(args), "{\"id\":\"msg:foods/a1:e1\",\"destPath\":\"%s\"}", raw_dest);
        root = call_reply("message.raw", args);
        assert_ok(root);
        json_decref(root);
    }
    TEST_ASSERT_TRUE(pav_exists(raw_dest));
    pavillion_stop();
}


void test_attachment_save_all(void) {
    json_t *root;
    char dest_dir[4096];
    char note[4096];
    char logo[4096];
    char again[4096];
    char args[8192];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", k_embed_mime, strlen(k_embed_mime)));

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(dest_dir, sizeof(dest_dir), g_cfg_dir, "saved-all"));
    TEST_ASSERT_EQUAL_INT(0, pav_platform()->mkdir_private(dest_dir));
    snprintf(args, sizeof(args), "{\"messageId\":\"msg:foods/a1:e1\",\"destDir\":\"%s\"}", dest_dir);
    root = call_reply("attachment.save_all", args);
    assert_ok(root);
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(note, sizeof(note), dest_dir, "note.pdf"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(logo, sizeof(logo), dest_dir, "logo.png"));
    TEST_ASSERT_TRUE(pav_exists(note));
    TEST_ASSERT_FALSE(pav_exists(logo));

    root = call_reply("attachment.save_all", args);
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(again, sizeof(again), dest_dir, "note-1.pdf"));
    TEST_ASSERT_TRUE(pav_exists(again));

    root = call_reply("attachment.save_all", "{\"messageId\":\"msg:foods/a1:e1\"}");
    assert_call_error(root, "bad_args", "destDir");
    json_decref(root);
    pavillion_stop();
}


void test_html_embed_lists_data_image_and_svg(void) {
    static const char mime[] =
        "From: Ann <a@b>\r\n"
        "Subject: Html pics\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "\r\n"
        "<html><head><style>"
        ".dot{background-image:url(\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==\")}"
        "</style></head><body>"
        "<img src=\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==\">"
        "<svg width=\"1\" height=\"1\"><rect width=\"1\" height=\"1\"/></svg>"
        "</body></html>\r\n";
    json_t *root;
    json_t *parts;
    size_t i;
    int saw_img = 0;
    int saw_css = 0;
    int saw_svg = 0;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    seed_body_account();
    TEST_ASSERT_EQUAL_INT(0, pav_body_store_bytes(1, "foods/a1", mime, strlen(mime)));
    root = call_reply("message.get", "{\"id\":\"msg:foods/a1:e1\"}");
    assert_ok(root);
    parts = json_object_get(json_object_get(root, "data"), "attachments");
    TEST_ASSERT_TRUE(json_is_array(parts));
    for (i = 0; i < json_array_size(parts); i++) {
        const char *id = json_string_value(json_object_get(json_array_get(parts, i), "partId"));
        const char *type = json_string_value(json_object_get(json_array_get(parts, i), "mime"));

        TEST_ASSERT_NOT_NULL(id);
        TEST_ASSERT_TRUE(strcmp(id, "html:done") != 0);
        TEST_ASSERT_TRUE(strcmp(id, "html:v2") != 0);
        if (strcmp(id, "html:img:1") == 0 || strcmp(id, "html:img:2") == 0) {
            TEST_ASSERT_EQUAL_STRING("image/png", type);
            if (strcmp(id, "html:img:1") == 0) {
                saw_img = 1;
            } else {
                saw_css = 1;
            }
        }
        if (strcmp(id, "html:svg:1") == 0) {
            const char *hash = json_string_value(json_object_get(json_array_get(parts, i), "blobId"));
            char url[320];
            PavBytes page;

            TEST_ASSERT_EQUAL_STRING("image/svg+xml", type);
            TEST_ASSERT_NOT_NULL(hash);
            snprintf(url, sizeof(url),
                     "{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://localhost/foods%%2Fa1/%s\",\"method\":\"GET\"}",
                     hash);
            memset(&page, 0, sizeof(page));
            TEST_ASSERT_EQUAL_INT(0, pav_protocol(url, &page));
            TEST_ASSERT_EQUAL_INT(200, page.status);
            TEST_ASSERT_NOT_NULL(page.body);
            TEST_ASSERT_NOT_NULL(strstr((char *)page.body, "xmlns=\"http://www.w3.org/2000/svg\""));
            pavillion_free(page.headers_json);
            pavillion_free(page.body);
            saw_svg = 1;
        }
    }
    TEST_ASSERT_EQUAL_INT(1, saw_img);
    TEST_ASSERT_EQUAL_INT(1, saw_css);
    TEST_ASSERT_EQUAL_INT(1, saw_svg);
    json_decref(root);
    pavillion_stop();
}


void test_attachment_200mb_extract_flat_memory(void) {
    char path[256];
    FILE *fp;
    PavMimeDoc doc;
    char block[65536];
    size_t i;
    const size_t bytes = 200u * 1024u * 1024u;
    PavMemoryInfo before;
    PavMemoryInfo after;
    int n;
    int64_t grew;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    n = snprintf(path, sizeof(path), "%s/huge200.eml", g_cfg_dir);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(path));
    fp = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(fp);
    fputs("From: Ann <a@b>\r\n"
          "Subject: Huge\r\n"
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
    memset(block, 'B', sizeof(block));
    for (i = 0; i < bytes / sizeof(block); i++) {
        TEST_ASSERT_EQUAL_INT((int)sizeof(block), (int)fwrite(block, 1, sizeof(block), fp));
    }
    fputs("\r\n--huge--\r\n", fp);
    TEST_ASSERT_EQUAL_INT(0, fclose(fp));

    TEST_ASSERT_EQUAL_INT(0, pav_posix_memory_info(&before));
    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(path, &doc));
    TEST_ASSERT_EQUAL_INT(0, pav_posix_memory_info(&after));
    TEST_ASSERT_EQUAL_INT(1, doc.part_n);
    TEST_ASSERT_NOT_NULL(doc.parts[0].path);
    TEST_ASSERT_EQUAL_INT64((int64_t)bytes, pav_file_size(doc.parts[0].path));
    grew = (int64_t)after.current_rss_kb - (int64_t)before.current_rss_kb;
    TEST_ASSERT_TRUE(grew < 96 * 1024);
    pav_mime_free(&doc);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_executable_warning_types);
    RUN_TEST(test_attachment_open_copies_to_runtime);
    RUN_TEST(test_attachment_save_and_raw);
    RUN_TEST(test_attachment_save_all);
    RUN_TEST(test_html_embed_lists_data_image_and_svg);
    RUN_TEST(test_attachment_200mb_extract_flat_memory);
    return UNITY_END();
}
