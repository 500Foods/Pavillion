#include "harness.h"
#include "unity.h"


void test_protocol_pav_link_emits_and_204(void) {
    PavBytes out;
    struct timespec ts;
    char pane[65];
    char url[160];
    char req[256];
    int rc;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    memset(&g_link_got, 0, sizeof(g_link_got));
    pav_on_event(link_test_cb, &g_link_got);

    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/0\","
                                          "\"method\":\"GET\",\"range\":\"\"}",
                                          &out));
    TEST_ASSERT_EQUAL_INT(204, out.status);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)out.body_len);
    TEST_ASSERT_NULL(out.body);
    TEST_ASSERT_NOT_NULL(strstr(out.headers_json, "no-store"));
    pavillion_free(out.headers_json);
    pavillion_free(out.body);

    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!g_link_got.hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
    TEST_ASSERT_EQUAL_INT(1, g_link_got.hit);
    TEST_ASSERT_EQUAL_STRING("link.clicked", g_link_got.name);
    TEST_ASSERT_EQUAL_STRING("{\"paneId\":\"isolation\",\"n\":0}", g_link_got.json);

    memset(&g_link_got, 0, sizeof(g_link_got));
    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/00\","
                                          "\"method\":\"GET\",\"range\":\"\"}",
                                          &out));
    TEST_ASSERT_EQUAL_INT(204, out.status);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);
    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!g_link_got.hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
    TEST_ASSERT_EQUAL_STRING("{\"paneId\":\"isolation\",\"n\":0}", g_link_got.json);

    memset(pane, 'a', 64);
    pane[64] = '\0';
    snprintf(url, sizeof(url), "pav-link://%s/9007199254740991", pane);
    snprintf(req, sizeof(req), "{\"scheme\":\"pav-link\",\"url\":\"%s\",\"method\":\"GET\",\"range\":\"\"}", url);
    memset(&g_link_got, 0, sizeof(g_link_got));
    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(req, &out));
    TEST_ASSERT_EQUAL_INT(204, out.status);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);
    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!g_link_got.hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
    TEST_ASSERT_EQUAL_INT(1, g_link_got.hit);
    TEST_ASSERT_NOT_NULL(strstr(g_link_got.json, "\"n\":9007199254740991"));

    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link:///0\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://bad pane/0\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/0/extra\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/-1\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/0?x=1\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-blob://isolation/0\",\"method\":\"GET\"}");
    assert_link_404("{\"scheme\":\"pav-link\",\"url\":\"pav-link://isolation/9007199254740992\",\"method\":\"GET\"}");
    {
        char long_pane[80];

        memset(long_pane, 'b', 65);
        long_pane[65] = '\0';
        snprintf(url, sizeof(url), "pav-link://%s/1", long_pane);
        snprintf(req, sizeof(req), "{\"scheme\":\"pav-link\",\"url\":\"%s\",\"method\":\"GET\"}", url);
        assert_link_404(req);
    }

    pav_on_event(NULL, NULL);
}


void test_protocol_unknown_scheme_404(void) {
    PavBytes out;

    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"nope\"}", &out));
    TEST_ASSERT_EQUAL_INT(404, out.status);
    TEST_ASSERT_NOT_NULL(out.headers_json);
    TEST_ASSERT_EQUAL_UINT(9, (unsigned)out.body_len);
    TEST_ASSERT_EQUAL_MEMORY("not found", out.body, 9);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);

    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://a/b\","
                                          "\"method\":\"GET\",\"range\":\"\"}",
                                          &out));
    TEST_ASSERT_EQUAL_INT(404, out.status);
    TEST_ASSERT_EQUAL_UINT(9, (unsigned)out.body_len);
    TEST_ASSERT_EQUAL_MEMORY("not found", out.body, 9);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);
}


void test_themes_catalog_and_asset(void) {
    json_t *root;
    json_t *data;
    json_t *themes;
    json_t *wrote;
    char path[256];
    char brand[256];
    char index_path[256];
    char *index_text = NULL;
    FILE *file;
    struct stat st;
    PavBytes out;
    unsigned char png[8] = {0x89, 'P', 'N', 'G', 0x00, 0x0d, 0x0a, 0x1a};
    char stored[64];
    size_t got;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    root = call_reply("themes.list", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING(g_cfg_dir, json_string_value(json_object_get(data, "folder")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(data, "chosen")));
    TEST_ASSERT_EQUAL_STRING(g_cfg_dir, json_string_value(json_object_get(data, "fallback")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "themes")));
    TEST_ASSERT_NULL(json_object_get(data, "missing"));
    json_decref(root);

    root = call_reply("themes.list", "{\"extra\":1}");
    assert_call_error(root, "bad_args", "unknown argument extra");
    json_decref(root);

    root = call_reply("themes.ensure", "{\"files\":[{\"name\":\"../x.theme\",\"text\":\"a\"}]}");
    assert_call_error(root, "bad_args", "bad theme name");
    json_decref(root);

    root = call_reply("themes.ensure",
                      "{\"files\":[{\"name\":\"Pavillion Dark.theme\",\"text\":\"/* Title: Dark */\\n\"}]}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    wrote = json_object_get(json_object_get(root, "data"), "wrote");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(wrote));
    TEST_ASSERT_EQUAL_STRING("Pavillion Dark.theme", json_string_value(json_array_get(wrote, 0)));
    json_decref(root);

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/Pavillion Dark.theme", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);

    root = call_reply("themes.ensure",
                      "{\"files\":[{\"name\":\"Pavillion Dark.theme\",\"text\":\"changed\"}]}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(json_object_get(root, "data"), "wrote")));
    json_decref(root);
    file = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL(file);
    got = fread(stored, 1, sizeof(stored) - 1, file);
    stored[got] = '\0';
    fclose(file);
    TEST_ASSERT_EQUAL_STRING("/* Title: Dark */\n", stored);

    root = call_reply("themes.list", "{}");
    themes = json_object_get(json_object_get(root, "data"), "themes");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(themes));
    TEST_ASSERT_EQUAL_STRING("/* Title: Dark */\n", json_string_value(json_object_get(json_array_get(themes, 0), "text")));
    json_decref(root);

    TEST_ASSERT_TRUE(snprintf(brand, sizeof(brand), "%s/brand", g_cfg_dir) < (int)sizeof(brand));
    TEST_ASSERT_EQUAL_INT(0, mkdir(brand, 0700));
    root = call_reply("themes.folder.set", "{\"folder\":\"brand\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING(brand, json_string_value(json_object_get(json_object_get(root, "data"), "folder")));
    json_decref(root);

    TEST_ASSERT_TRUE(snprintf(index_path, sizeof(index_path), "%s/Pavillion.json", g_cfg_dir) < (int)sizeof(index_path));
    file = fopen(index_path, "rb");
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_EQUAL_INT(0, fseek(file, 0, SEEK_END));
    got = (size_t)ftell(file);
    TEST_ASSERT_TRUE(got > 0 && got < 100000);
    rewind(file);
    index_text = malloc(got + 1);
    TEST_ASSERT_NOT_NULL(index_text);
    TEST_ASSERT_EQUAL_UINT(got, fread(index_text, 1, got, file));
    index_text[got] = '\0';
    fclose(file);
    TEST_ASSERT_NOT_NULL(strstr(index_text, "\"themes_folder\": \"brand\""));
    free(index_text);

    root = call_reply("themes.list", "{}");
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING(brand, json_string_value(json_object_get(data, "folder")));
    TEST_ASSERT_EQUAL_STRING("brand", json_string_value(json_object_get(data, "chosen")));
    TEST_ASSERT_EQUAL_STRING(g_cfg_dir, json_string_value(json_object_get(data, "fallback")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "themes")));
    json_decref(root);

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/Extra.theme", brand) < (int)sizeof(path));
    write_text(path, "/* Title: Extra */\n");
    root = call_reply("themes.list", "{}");
    themes = json_object_get(json_object_get(root, "data"), "themes");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(themes));
    TEST_ASSERT_EQUAL_STRING("Extra.theme", json_string_value(json_object_get(json_array_get(themes, 0), "name")));
    json_decref(root);

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/logo.png", brand) < (int)sizeof(path));
    file = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(file);
    TEST_ASSERT_EQUAL_UINT(sizeof(png), fwrite(png, 1, sizeof(png), file));
    fclose(file);

    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-theme\",\"url\":\"pav-theme://logo.png\"}", &out));
    TEST_ASSERT_EQUAL_INT(200, out.status);
    TEST_ASSERT_EQUAL_UINT(sizeof(png), (unsigned)out.body_len);
    TEST_ASSERT_EQUAL_MEMORY(png, out.body, sizeof(png));
    TEST_ASSERT_NOT_NULL(strstr(out.headers_json, "image/png"));
    pavillion_free(out.headers_json);
    pavillion_free(out.body);

    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol("{\"scheme\":\"pav-theme\",\"url\":\"pav-theme://../logo.png\"}", &out));
    TEST_ASSERT_EQUAL_INT(404, out.status);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);

    root = call_reply("themes.folder.set", "{\"folder\":\"no-such\"}");
    assert_call_error(root, "bad_args", "not a directory");
    json_decref(root);

    unlink(path);
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/Extra.theme", brand) < (int)sizeof(path));
    unlink(path);
    TEST_ASSERT_EQUAL_INT(0, rmdir(brand));
    root = call_reply("themes.list", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "missing")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "themes")));
    json_decref(root);

    root = call_reply("themes.folder.set", "{\"folder\":\"\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING(g_cfg_dir, json_string_value(json_object_get(json_object_get(root, "data"), "folder")));
    json_decref(root);
    root = call_reply("themes.list", "{}");
    themes = json_object_get(json_object_get(root, "data"), "themes");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(themes));
    TEST_ASSERT_EQUAL_STRING("Pavillion Dark.theme", json_string_value(json_object_get(json_array_get(themes, 0), "name")));
    json_decref(root);
}

typedef struct SubmitWait {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status;
} SubmitWait;

static void submit_done(void *user, PavBytes *out) {
    SubmitWait *wait = user;

    pthread_mutex_lock(&wait->mu);
    wait->status = out != NULL ? out->status : 0;
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
    if (out != NULL) {
        pavillion_free(out->headers_json);
        pavillion_free(out->body);
    }
}

void test_protocol_submit_runs_off_caller(void) {
    SubmitWait wait;
    struct timespec ts;
    int rc;

    memset(&wait, 0, sizeof(wait));
    pthread_mutex_init(&wait.mu, NULL);
    pthread_cond_init(&wait.cv, NULL);
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol_submit("{\"scheme\":\"nope\"}", submit_done, &wait));
    pthread_mutex_lock(&wait.mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!wait.done) {
        rc = pthread_cond_timedwait(&wait.cv, &wait.mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&wait.mu);
    TEST_ASSERT_EQUAL_INT(1, wait.done);
    TEST_ASSERT_EQUAL_INT(404, wait.status);
    pavillion_stop();
    pthread_cond_destroy(&wait.cv);
    pthread_mutex_destroy(&wait.mu);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_protocol_pav_link_emits_and_204);
    RUN_TEST(test_protocol_unknown_scheme_404);
    RUN_TEST(test_themes_catalog_and_asset);
    RUN_TEST(test_protocol_submit_runs_off_caller);
    return UNITY_END();
}
