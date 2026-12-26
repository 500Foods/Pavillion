#include "harness.h"
#include "unity.h"


void test_prefs_round_trip_clamp_and_mask(void) {
    PavShellPrefs prefs;
    char err[256];
    char path[160];
    struct stat st;

    memset(&prefs, 0, sizeof(prefs));
    TEST_ASSERT_EQUAL_INT(-1, pavillion_prefs_get(&prefs));
    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(0, prefs.window_maximized);
    TEST_ASSERT_EQUAL_INT(1200, prefs.window_width);
    TEST_ASSERT_EQUAL_INT(800, prefs.window_height);
    TEST_ASSERT_EQUAL_INT(0, prefs.window_x_set);
    TEST_ASSERT_EQUAL_INT(0, prefs.window_y_set);
    TEST_ASSERT_EQUAL_STRING("system", prefs.chrome);

    prefs.window_width = 1500;
    prefs.window_height = 900;
    prefs.window_x_set = 1;
    prefs.window_y_set = 1;
    prefs.window_x = 12;
    prefs.window_y = 34;
    prefs.window_maximized = 0;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    memset(&prefs, 0, sizeof(prefs));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(1500, prefs.window_width);
    TEST_ASSERT_EQUAL_INT(900, prefs.window_height);
    TEST_ASSERT_EQUAL_INT(1, prefs.window_x_set);
    TEST_ASSERT_EQUAL_INT(1, prefs.window_y_set);
    TEST_ASSERT_EQUAL_INT(12, prefs.window_x);
    TEST_ASSERT_EQUAL_INT(34, prefs.window_y);
    TEST_ASSERT_EQUAL_STRING("system", prefs.chrome);

    prefs.window_width = 111;
    TEST_ASSERT_EQUAL_INT(-1, pavillion_prefs_apply(&prefs, 0, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "nothing to save"));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(1500, prefs.window_width);

    prefs.window_width = 1600;
    prefs.window_height = 1000;
    prefs.window_maximized = 1;
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(1600, prefs.window_width);
    TEST_ASSERT_EQUAL_INT(1000, prefs.window_height);
    TEST_ASSERT_EQUAL_INT(1, prefs.window_maximized);
    TEST_ASSERT_EQUAL_STRING("system", prefs.chrome);

    memcpy(prefs.chrome, "nope", sizeof("nope"));
    TEST_ASSERT_EQUAL_INT(-1, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "chrome"));
    memcpy(prefs.chrome, "system", sizeof("system"));
    prefs.window_width = 10;
    TEST_ASSERT_EQUAL_INT(-1, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "window size"));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(1600, prefs.window_width);
    TEST_ASSERT_EQUAL_STRING("system", prefs.chrome);

    prefs.window_x_set = 0;
    prefs.window_y_set = 0;
    prefs.window_maximized = 0;
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);

    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(-1, pavillion_prefs_apply(&prefs, PAV_PREFS_WINDOW, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "not running"));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pavillion_prefs_get(&prefs));
    TEST_ASSERT_EQUAL_INT(1600, prefs.window_width);
    TEST_ASSERT_EQUAL_INT(1000, prefs.window_height);
    TEST_ASSERT_EQUAL_INT(0, prefs.window_maximized);
    TEST_ASSERT_EQUAL_INT(0, prefs.window_x_set);
    TEST_ASSERT_EQUAL_INT(0, prefs.window_y_set);
    TEST_ASSERT_EQUAL_STRING("system", prefs.chrome);
    pavillion_stop();
}


void test_missing_ui_is_inserted(void) {
    char path[160];
    char err[256];
    struct stat st;
    char *text;
    char *ui;
    char *zoom;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/profiles", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, mkdir(path, 0700));
    snprintf(path, sizeof(path), "%s/Pavillion.json", g_cfg_dir);
    write_index(path, "default.json", "profiles");
    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    write_text(path,
        "{\"kind\":\"pavillion-profile\",\"schema\":1,\"id\":\"default\",\"name\":\"Default\","
        "\"note\":\"keep-me\","
        "\"storage\":{\"engine\":\"sqlite\",\"path\":\"default.sqlite\"},"
        "\"logs\":\"logs/default.log\",\"blobs\":\"blobs/default\",\"cache\":\"cache/default\","
        "\"accounts\":[],"
        "\"preferences\":{\"timezone\":\"America/Vancouver\",\"week_start\":\"monday\","
        "\"time_format\":\"24h\",\"theme\":\"system\",\"density\":\"comfortable\","
        "\"zoom\":{\"shell\":1},"
        "\"window\":{\"maximized\":false,\"width\":1200,\"height\":800,"
        "\"x\":null,\"y\":null,\"chrome\":\"system\"}}}");
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_get(&ui, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"shell\": 1"));
    TEST_ASSERT_NULL(strstr(ui, "navButtons"));
    TEST_ASSERT_NULL(strstr(ui, "\"width\""));
    free(ui);
    text = slurp(path);
    TEST_ASSERT_NOT_NULL(strstr(text, "keep-me"));
    TEST_ASSERT_NOT_NULL(strstr(text, "\"schema\": 1"));
    zoom = strstr(text, "\"zoom\"");
    ui = strstr(text, "\"ui\"");
    TEST_ASSERT_NOT_NULL(zoom);
    TEST_ASSERT_NOT_NULL(ui);
    TEST_ASSERT_TRUE(zoom > ui);
    free(text);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    pavillion_stop();
}


void test_ui_blob_round_trip(void) {
    char err[256];
    char *ui = NULL;
    char *big;
    size_t i;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_get(&ui, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"width\": 320"));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"shell\": 1"));
    free(ui);
    ui = NULL;

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_set("{\"zoom\":{\"shell\":9},\"nav\":{\"width\":1},\"note\":\"kept\"}",
                                              err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_get(&ui, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"shell\": 9"));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"width\": 1"));
    TEST_ASSERT_NOT_NULL(strstr(ui, "kept"));
    free(ui);
    ui = NULL;

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pavillion_ui_set("[]", err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "object"));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pavillion_ui_set("{\"password\":\"x\"}", err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "password"));
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_get(&ui, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(ui, "\"shell\": 9"));
    TEST_ASSERT_NULL(strstr(ui, "password"));
    free(ui);

    big = malloc(PAV_UI_JSON_MAX + 64);
    TEST_ASSERT_NOT_NULL(big);
    memcpy(big, "{\"pad\":\"", 8);
    for (i = 8; i < PAV_UI_JSON_MAX + 8; i++) {
        big[i] = 'a';
    }
    memcpy(big + PAV_UI_JSON_MAX + 8, "\"}", 3);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pavillion_ui_set(big, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "too large"));
    free(big);
    pavillion_stop();
}


void test_profile_migrates_old_zoom_into_ui(void) {
    char path[160];
    char err[256];
    char *fixture;
    char *text;
    char *again;
    char *ui;
    char *zoom;
    char *blob = NULL;

    open_log();
    fixture = slurp("tests/fixtures/default-2026-10-16.json");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/profiles", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, mkdir(path, 0700));
    snprintf(path, sizeof(path), "%s/Pavillion.json", g_cfg_dir);
    write_index(path, "default.json", "profiles");
    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    write_text(path, fixture);
    free(fixture);
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_ui_get(&blob, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(blob, "1.7"));
    TEST_ASSERT_NOT_NULL(strstr(blob, "1.45"));
    TEST_ASSERT_NOT_NULL(strstr(blob, "354"));
    TEST_ASSERT_NOT_NULL(strstr(blob, "paper-plane"));
    free(blob);
    text = slurp(path);
    TEST_ASSERT_NOT_NULL(strstr(text, "\"schema\": 1"));
    TEST_ASSERT_NOT_NULL(strstr(text, "2361"));
    zoom = strstr(text, "\"zoom\"");
    ui = strstr(text, "\"ui\"");
    TEST_ASSERT_NOT_NULL(zoom);
    TEST_ASSERT_NOT_NULL(ui);
    TEST_ASSERT_TRUE(zoom > ui);
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    again = slurp(path);
    TEST_ASSERT_EQUAL_STRING(text, again);
    free(text);
    free(again);
    pavillion_stop();
}


void test_kit_and_icons_read_after_start(void) {
    char err[512];
    char kit_buf[256];
    char *icons_json = NULL;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    err[0] = '\0';
    kit_buf[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_kit_get(kit_buf, sizeof(kit_buf), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("4a6b47ce22", kit_buf);

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_icons_get(&icons_json, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(icons_json);
    free(icons_json);
    icons_json = NULL;

    pavillion_stop();
}


void test_kit_and_icons_apply_round_trip(void) {
    char err[512];
    char kit_buf[256];
    char *icons_json = NULL;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_kit_apply("abc123", err, sizeof(err)));
    kit_buf[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_kit_get(kit_buf, sizeof(kit_buf), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("abc123", kit_buf);

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pavillion_icons_apply("{\"save\":\"fa-solid fa-save\"}", err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pavillion_icons_get(&icons_json, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(icons_json);
    TEST_ASSERT_NOT_NULL(strstr(icons_json, "fa-solid fa-save"));
    free(icons_json);
    icons_json = NULL;

    pavillion_stop();
}


void test_cfg_str_defaults_and_rejects_wrong_type(void) {
    json_t *obj = json_object();
    char out[16];
    char err[64];

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, cfg_str(obj, "name", "fallback", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("fallback", out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_str(obj, "name", "kept", err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_str(obj, "name", "fallback", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("kept", out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(obj, "name", 1, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, cfg_str(obj, "name", "fallback", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "name"));

    json_object_del(obj, "name");
    TEST_ASSERT_EQUAL_INT(-1, cfg_str(obj, "name", NULL, out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "name"));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_str(obj, "name", "this-value-is-too-long", err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, cfg_str(obj, "name", NULL, out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "too long"));

    json_decref(obj);
}


void test_cfg_num_range_clamps_and_steps(void) {
    json_t *obj = json_object();
    double out = -1;
    double written = -1;
    char err[64];

    TEST_ASSERT_EQUAL_INT(0, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0.25, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.5, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_num(obj, "n", 0.4, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.4, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0.25, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.5, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_num(obj, "n", 2.0, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(1.0, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_num(obj, "n", -1.0, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.0, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_str(obj, "n", "nope", err, sizeof(err)));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, cfg_num_range(obj, "n", 0.5, 0.0, 1.0, 0, &out, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "n"));
    TEST_ASSERT_EQUAL_INT(0, cfg_set_num(obj, "n", 0.4, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.4, json_real_value(json_object_get(obj, "n")));

    out = 0;
    TEST_ASSERT_EQUAL_INT(-1, cfg_set_num_range(obj, "n", 0.0 / 0.0, 0.0, 1.0, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.4, json_real_value(json_object_get(obj, "n")));
    TEST_ASSERT_EQUAL_DOUBLE(0, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_num_range(obj, "n", 0.4, 0.0, 1.0, 0.25, &written, err, sizeof(err)));
    TEST_ASSERT_EQUAL_DOUBLE(0.5, written);
    TEST_ASSERT_EQUAL_DOUBLE(0.5, json_real_value(json_object_get(obj, "n")));

    json_decref(obj);
}


void test_cfg_int_range_clamps_and_steps(void) {
    json_t *obj = json_object();
    int out = -1;
    int written = -1;
    char err[64];

    TEST_ASSERT_EQUAL_INT(0, cfg_int_range(obj, "n", 14, 0, 100, 10, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(10, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(obj, "n", 14, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_int_range(obj, "n", 0, 0, 100, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(14, out);
    TEST_ASSERT_EQUAL_INT(0, cfg_int_range(obj, "n", 0, 0, 100, 10, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(10, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(obj, "n", 15, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_int_range(obj, "n", 0, 0, 100, 10, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(20, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(obj, "n", 250, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_int_range(obj, "n", 0, 0, 100, 0, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(100, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_num(obj, "n", 1.0, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, cfg_int_range(obj, "n", 0, 0, 100, 0, &out, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "n"));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int_range(obj, "n", 14, 0, 100, 10, &written, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(10, written);
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(obj, "n")));

    json_decref(obj);
}


void test_cfg_bool_defaults_and_rejects_wrong_type(void) {
    json_t *obj = json_object();
    int out = -1;
    char err[64];

    TEST_ASSERT_EQUAL_INT(0, cfg_bool(obj, "on", 1, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(1, out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_bool(obj, "on", 0, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_bool(obj, "on", 1, &out, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, out);
    TEST_ASSERT_TRUE(json_is_false(json_object_get(obj, "on")));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_str(obj, "on", "yes", err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, cfg_bool(obj, "on", 1, &out, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "on"));
    TEST_ASSERT_TRUE(json_is_string(json_object_get(obj, "on")));

    json_decref(obj);
}


void test_cfg_enum_rejects_unknown(void) {
    json_t *obj = json_object();
    char out[16];
    char err[80];
    static const char *const allowed[] = {"system", "hidden", NULL};

    TEST_ASSERT_EQUAL_INT(0, cfg_enum(obj, "chrome", allowed, "system", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("system", out);

    TEST_ASSERT_EQUAL_INT(0, cfg_set_enum(obj, "chrome", "hidden", allowed, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, cfg_enum(obj, "chrome", allowed, "system", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("hidden", out);

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, cfg_set_enum(obj, "chrome", "nope", allowed, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "chrome"));
    TEST_ASSERT_EQUAL_STRING("hidden", json_string_value(json_object_get(obj, "chrome")));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(obj, "chrome", 1, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(-1, cfg_enum(obj, "chrome", allowed, "system", out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "chrome"));

    json_object_del(obj, "chrome");
    TEST_ASSERT_EQUAL_INT(-1, cfg_enum(obj, "chrome", allowed, NULL, out, sizeof(out), err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "chrome"));

    json_decref(obj);
}


void test_cfg_obj_and_at_do_not_replace_or_create(void) {
    json_t *root = json_object();
    json_t *prefs;
    json_t *ui;
    json_t *nav;
    char err[64];

    TEST_ASSERT_NULL(cfg_at(root, "preferences.ui.nav"));
    TEST_ASSERT_NULL(json_object_get(root, "preferences"));

    prefs = cfg_obj(root, "preferences", 1);
    TEST_ASSERT_TRUE(json_is_object(prefs));
    TEST_ASSERT_EQUAL_PTR(prefs, cfg_obj(root, "preferences", 0));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_str(prefs, "ui", "nope", err, sizeof(err)));
    TEST_ASSERT_NULL(cfg_obj(prefs, "ui", 1));
    TEST_ASSERT_TRUE(json_is_string(json_object_get(prefs, "ui")));

    json_object_del(prefs, "ui");
    ui = cfg_obj(prefs, "ui", 1);
    nav = cfg_obj(ui, "nav", 1);
    TEST_ASSERT_EQUAL_INT(0, cfg_set_int(nav, "width", 320, err, sizeof(err)));
    TEST_ASSERT_EQUAL_PTR(nav, cfg_at(root, "preferences.ui.nav"));
    TEST_ASSERT_EQUAL_INT(320, (int)json_integer_value(cfg_at(root, "preferences.ui.nav.width")));

    TEST_ASSERT_EQUAL_INT(0, cfg_set_null(nav, "x", err, sizeof(err)));
    TEST_ASSERT_TRUE(json_is_null(cfg_at(root, "preferences.ui.nav.x")));
    TEST_ASSERT_NULL(cfg_at(root, "preferences.ui.missing"));
    TEST_ASSERT_NULL(json_object_get(ui, "missing"));
    TEST_ASSERT_NULL(cfg_at(root, "preferences.ui.nav."));

    json_decref(root);
}


void test_profile_read_kit_skips_zoom_window(void) {
    PavProfile *profile = NULL;
    char err[256];
    char kit_buf[64];
    char *icons = NULL;

    TEST_ASSERT_EQUAL_INT(0, pav_profile_parse(k_default_profile, &profile, err, sizeof(err)));

    kit_buf[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_profile_read_kit(profile, kit_buf, sizeof(kit_buf), err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("4a6b47ce22", kit_buf);

    TEST_ASSERT_EQUAL_INT(0, pav_profile_read_icons(profile, &icons, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(icons);
    free(icons);

    pav_profile_free(profile);
}


void test_profile_write_is_atomic(void) {
    char path[160];
    char tmp[180];
    char err[256];
    char *body = NULL;
    char *expected = NULL;
    char *file = NULL;
    char *after = NULL;
    PavConfigLoad *load = NULL;
    struct stat st;
    size_t n;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_config_ensure(g_cfg_dir, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pav_config_load(g_cfg_dir, &load, err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("ready", load->state);
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(load->profile->doc, "name", json_string("Renamed")));

    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, pav_profile_store(path, load->profile, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    TEST_ASSERT_TRUE(stat(tmp, &st) != 0);

    TEST_ASSERT_EQUAL_INT(0, pav_profile_rewrite(load->profile, &body));
    n = strlen(body);
    expected = malloc(n + 2);
    TEST_ASSERT_NOT_NULL(expected);
    memcpy(expected, body, n);
    expected[n] = '\n';
    expected[n + 1] = '\0';
    file = slurp(path);
    TEST_ASSERT_EQUAL_STRING(expected, file);

    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(load->profile->doc, "name", json_string("Again")));
    pav_platform_fake_abort_next_write();
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pav_profile_store(path, load->profile, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "cannot write"));
    after = slurp(path);
    TEST_ASSERT_EQUAL_STRING(file, after);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    TEST_ASSERT_TRUE(stat(tmp, &st) != 0);

    free(body);
    free(expected);
    free(file);
    free(after);
    pav_config_load_free(load);
}


void test_prefs_set_log_level(void) {
    char profile_path[160];
    char index_path[160];
    char *before;
    char *after;
    char *text;
    json_t *root;
    json_t *data;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_TRUE(snprintf(profile_path, sizeof(profile_path), "%s/profiles/default.json", g_cfg_dir) <
                     (int)sizeof(profile_path));
    TEST_ASSERT_TRUE(snprintf(index_path, sizeof(index_path), "%s/Pavillion.json", g_cfg_dir) <
                     (int)sizeof(index_path));
    before = slurp(profile_path);
    root = call_reply("prefs.get", "{}");
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("info", json_string_value(json_object_get(data, "logLevel")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"logLevel\":\"warn\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("warn", json_string_value(json_object_get(data, "logLevel")));
    TEST_ASSERT_EQUAL_STRING("system", json_string_value(json_object_get(data, "theme")));
    json_decref(root);
    after = slurp(profile_path);
    TEST_ASSERT_EQUAL_STRING(before, after);
    free(before);
    free(after);
    text = slurp(index_path);
    TEST_ASSERT_NOT_NULL(strstr(text, "\"log_level\": \"warn\""));
    free(text);

    /* logLevel is the view default only: an INFO line is still captured. */
    pav_log("core", PAV_INFO, 0, "h3-level-captured");
    pav_log("core", PAV_WARN, 0, "h3-level-kept");
    pav_log_flush();
    text = slurp(g_log_path);
    TEST_ASSERT_NOT_NULL(strstr(text, "h3-level-captured"));
    TEST_ASSERT_NOT_NULL(strstr(text, "h3-level-kept"));
    free(text);

    root = call_reply("prefs.set", "{\"logLevel\":\"loud\"}");
    assert_call_error(root, "bad_args", "logLevel");
    json_decref(root);

    root = call_reply("prefs.set", "{\"logLevel\":\"trace\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING("trace", json_string_value(json_object_get(json_object_get(root, "data"), "logLevel")));
    json_decref(root);
}


void test_index_log_level_and_prefs_saved(void) {
    char path[160];
    char *text;
    json_t *root;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("core", PAV_DEBUG, 0, "debug-hidden-h2");
    root = call_reply("prefs.ui.set", "{\"zoom\":{\"log\":1}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    pav_log_flush();
    text = slurp(g_log_path);
    /* log_level info no longer filters capture (H-4 Lock, Levels). */
    TEST_ASSERT_NOT_NULL(strstr(text, "debug-hidden-h2"));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG config  prefs saved"));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG config  prefs saved: zoom.log"));
    free(text);

    pavillion_stop();
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/Pavillion.json", g_cfg_dir) < (int)sizeof(path));
    write_text(path,
               "{\n"
               "  \"kind\": \"pavillion-index\",\n"
               "  \"schema\": 1,\n"
               "  \"active\": \"default.json\",\n"
               "  \"profile_dir\": \"profiles\",\n"
               "  \"log_level\": \"debug\"\n"
               "}\n");
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("core", PAV_DEBUG, 0, "debug-visible-h2");
    root = call_reply("prefs.ui.set", "{\"zoom\":{\"log\":1.05}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    pav_log_flush();
    text = slurp(g_log_path);
    TEST_ASSERT_NOT_NULL(strstr(text, "debug-visible-h2"));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG config  prefs saved"));
    free(text);
}


void test_prefs_cache_round_trip(void) {
    json_t *root;
    json_t *cache;
    char dir[160];
    char path[320];
    char *text;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("prefs.get", "{}");
    cache = json_object_get(json_object_get(root, "data"), "cache");
    TEST_ASSERT_TRUE(json_is_object(cache));
    TEST_ASSERT_EQUAL_INT(2048, (int)json_integer_value(json_object_get(cache, "bodiesMb")));
    TEST_ASSERT_EQUAL_INT(4096, (int)json_integer_value(json_object_get(cache, "blobsMb")));
    TEST_ASSERT_EQUAL_INT(10000, (int)json_integer_value(json_object_get(cache, "listRows")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(cache, "inlineMb")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"bodiesMb\":100}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    cache = json_object_get(json_object_get(root, "data"), "cache");
    TEST_ASSERT_EQUAL_INT(100, (int)json_integer_value(json_object_get(cache, "bodiesMb")));
    TEST_ASSERT_EQUAL_INT(4096, (int)json_integer_value(json_object_get(cache, "blobsMb")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"blobsMb\":50}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    cache = json_object_get(json_object_get(root, "data"), "cache");
    TEST_ASSERT_EQUAL_INT(100, (int)json_integer_value(json_object_get(cache, "bodiesMb")));
    TEST_ASSERT_EQUAL_INT(50, (int)json_integer_value(json_object_get(cache, "blobsMb")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"bodiesMb\":0}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":0}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":10001}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":\"no\"}}");
    assert_call_error(root, "bad_args", "integer");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"bodiesMb\":\"no\"}}");
    assert_call_error(root, "bad_args", "integer");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{}}");
    assert_call_error(root, "bad_args", "empty");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"nope\":1}}");
    assert_call_error(root, "bad_args", "cache.nope");
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":1}");
    assert_call_error(root, "bad_args", "object");
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(dir, sizeof(dir), g_cfg_dir, "profiles"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(path, sizeof(path), dir, "default.json"));
    text = slurp(path);
    TEST_ASSERT_NOT_NULL(strstr(text, "\"bodiesMb\": 100"));
    TEST_ASSERT_NOT_NULL(strstr(text, "\"blobsMb\": 50"));
    TEST_ASSERT_NOT_NULL(strstr(text, "\"listRows\": 10000"));
    TEST_ASSERT_NOT_NULL(strstr(text, "\"inlineMb\": 2"));
    free(text);

    root = call_reply("prefs.set", "{\"cache\":{\"inlineMb\":3}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    cache = json_object_get(json_object_get(root, "data"), "cache");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(cache, "inlineMb")));
    TEST_ASSERT_EQUAL_INT(100, (int)json_integer_value(json_object_get(cache, "bodiesMb")));
    json_decref(root);
    root = call_reply("prefs.set", "{\"cache\":{\"inlineMb\":0}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
}


void test_profile_mail_css_extra_fill(void) {
    PavProfile *profile = NULL;
    char err[256];
    char *nomail;
    char *bad;

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_profile_parse(k_default_profile, &profile, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, profile->cache_filled);
    pav_profile_free(profile);
    profile = NULL;

    nomail = replace_once(k_default_profile,
                          "    \"mail\": {\n      \"cssExtra\": [],\n      \"remoteImageMb\": 10,\n"
                          "      \"remoteImageCount\": 500,\n      \"remoteImagesMb\": 50,\n"
                          "      \"remoteImageSec\": 8,\n      \"remoteImagesSec\": 20,\n"
                          "      \"readingWpm\": 250,\n      \"markReadMs\": 1000,\n"
                          "      \"composeFormat\": \"html\"\n    },\n",
                          "");
    TEST_ASSERT_NOT_NULL(nomail);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_profile_parse(nomail, &profile, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(1, profile->cache_filled);
    {
        json_t *extra = json_object_get(
            json_object_get(json_object_get((json_t *)profile->doc, "preferences"), "mail"), "cssExtra");

        TEST_ASSERT_TRUE(json_is_array(extra));
        TEST_ASSERT_EQUAL_UINT(0, (unsigned)json_array_size(extra));
    }
    TEST_ASSERT_EQUAL_INT(10, profile->remote_image_mb);
    TEST_ASSERT_EQUAL_INT(500, profile->remote_image_count);
    TEST_ASSERT_EQUAL_INT(50, profile->remote_images_mb);
    TEST_ASSERT_EQUAL_INT(8, profile->remote_image_sec);
    TEST_ASSERT_EQUAL_INT(20, profile->remote_images_sec);
    pav_profile_free(profile);
    profile = NULL;
    free(nomail);

    bad = replace_once(k_default_profile, "\"cssExtra\": []", "\"cssExtra\": [\"position\"]");
    TEST_ASSERT_NOT_NULL(bad);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pav_profile_parse(bad, &profile, err, sizeof(err)));
    TEST_ASSERT_NULL(profile);
    TEST_ASSERT_NOT_NULL(strstr(err, "outside the rule"));
    free(bad);

    bad = replace_once(k_default_profile, "\"cssExtra\": []", "\"cssExtra\": {}");
    TEST_ASSERT_NOT_NULL(bad);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pav_profile_parse(bad, &profile, err, sizeof(err)));
    TEST_ASSERT_NULL(profile);
    TEST_ASSERT_NOT_NULL(strstr(err, "not an array"));
    free(bad);

    bad = replace_once(k_default_profile,
                       "    \"mail\": {\n      \"cssExtra\": [],\n      \"remoteImageMb\": 10,\n"
                       "      \"remoteImageCount\": 500,\n      \"remoteImagesMb\": 50,\n"
                       "      \"remoteImageSec\": 8,\n      \"remoteImagesSec\": 20,\n"
                       "      \"readingWpm\": 250,\n      \"markReadMs\": 1000,\n"
                       "      \"composeFormat\": \"html\"\n    },\n",
                       "    \"mail\": {\n      \"split\": 0.5,\n      \"min\": 0.25,\n      \"max\": 0.75,\n"
                       "      \"cssExtra\": [\"gap\"]\n    },\n");
    TEST_ASSERT_NOT_NULL(bad);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_profile_parse(bad, &profile, err, sizeof(err)));
    {
        int changed = 0;

        err[0] = '\0';
        TEST_ASSERT_EQUAL_INT(0, pav_profile_migrate_ui(profile, &changed, err, sizeof(err)));
        TEST_ASSERT_EQUAL_INT(1, changed);
    }
    {
        json_t *prefs = json_object_get((json_t *)profile->doc, "preferences");
        json_t *mail = json_object_get(prefs, "mail");
        json_t *ui_mail = json_object_get(json_object_get(prefs, "ui"), "mail");

        TEST_ASSERT_NOT_NULL(json_object_get(ui_mail, "split"));
        TEST_ASSERT_NULL(json_object_get(mail, "split"));
        TEST_ASSERT_EQUAL_STRING("gap", json_string_value(json_array_get(json_object_get(mail, "cssExtra"), 0)));
    }
    pav_profile_free(profile);
    free(bad);
}


void test_prefs_mail_css_extra(void) {
    json_t *root;
    json_t *extra;
    char dir[160];
    char path[320];
    char *text;
    char big[2048];
    size_t used;
    int i;
    int n;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("prefs.get", "{}");
    extra = json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "cssExtra");
    TEST_ASSERT_TRUE(json_is_array(extra));
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)json_array_size(extra));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "messageTheme")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{\"messageTheme\":\"light\"}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING("light", json_string_value(json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "messageTheme")));
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"gap\"]}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING("light", json_string_value(json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "messageTheme")));
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"messageTheme\":\"sepia\"}}");
    assert_call_error(root, "bad_args", "light or dark");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[]}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"gap\",\"color\",\"gap\"]}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    extra = json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "cssExtra");
    TEST_ASSERT_EQUAL_UINT(3, (unsigned)json_array_size(extra));
    TEST_ASSERT_EQUAL_STRING("gap", json_string_value(json_array_get(extra, 0)));
    TEST_ASSERT_EQUAL_STRING("color", json_string_value(json_array_get(extra, 1)));
    TEST_ASSERT_EQUAL_STRING("gap", json_string_value(json_array_get(extra, 2)));
    json_decref(root);

    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("prefs.get", "{}");
    extra = json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "cssExtra");
    TEST_ASSERT_EQUAL_UINT(3, (unsigned)json_array_size(extra));
    TEST_ASSERT_EQUAL_STRING("gap", json_string_value(json_array_get(extra, 0)));
    TEST_ASSERT_EQUAL_STRING("color", json_string_value(json_array_get(extra, 1)));
    TEST_ASSERT_EQUAL_STRING("gap", json_string_value(json_array_get(extra, 2)));
    TEST_ASSERT_EQUAL_STRING("light", json_string_value(json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "messageTheme")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[]}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    extra = json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "cssExtra");
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)json_array_size(extra));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{}}");
    assert_call_error(root, "bad_args", "empty");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"nope\":[]}}");
    assert_call_error(root, "bad_args", "mail.nope");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":1}");
    assert_call_error(root, "bad_args", "object");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":\"gap\"}}");
    assert_call_error(root, "bad_args", "array");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[1]}}");
    assert_call_error(root, "bad_args", "string");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"position\"]}}");
    assert_call_error(root, "bad_args", "outside the rule");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"behavior\"]}}");
    assert_call_error(root, "bad_args", "outside the rule");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"-moz-binding\"]}}");
    assert_call_error(root, "bad_args", "outside the rule");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"Gap\"]}}");
    assert_call_error(root, "bad_args", "outside the rule");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"\"]}}");
    assert_call_error(root, "bad_args", "outside the rule");
    json_decref(root);

    used = (size_t)snprintf(big, sizeof(big), "{\"mail\":{\"cssExtra\":[");
    for (i = 0; i < 33; i++) {
        n = snprintf(big + used, sizeof(big) - used, "%s\"p%d\"", i ? "," : "", i);
        TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof(big) - used);
        used += (size_t)n;
    }
    TEST_ASSERT_TRUE(used + 3 < sizeof(big));
    memcpy(big + used, "]}}", 4);
    root = call_reply("prefs.set", big);
    assert_call_error(root, "bad_args", "too many");
    json_decref(root);

    root = call_reply("prefs.get", "{}");
    extra = json_object_get(json_object_get(json_object_get(root, "data"), "mail"), "cssExtra");
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)json_array_size(extra));
    json_decref(root);

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(dir, sizeof(dir), g_cfg_dir, "profiles"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(path, sizeof(path), dir, "default.json"));
    text = slurp(path);
    TEST_ASSERT_NOT_NULL(strstr(text, "\"cssExtra\": []"));
    free(text);
}


void test_prefs_mail_load_caps(void) {
    json_t *root;
    json_t *mail;
    char *missing;
    PavProfile *profile = NULL;
    char err[256];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("prefs.get", "{}");
    mail = json_object_get(json_object_get(root, "data"), "mail");
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(mail, "remoteImageMb")));
    TEST_ASSERT_EQUAL_INT(500, (int)json_integer_value(json_object_get(mail, "remoteImageCount")));
    TEST_ASSERT_EQUAL_INT(50, (int)json_integer_value(json_object_get(mail, "remoteImagesMb")));
    TEST_ASSERT_EQUAL_INT(8, (int)json_integer_value(json_object_get(mail, "remoteImageSec")));
    TEST_ASSERT_EQUAL_INT(20, (int)json_integer_value(json_object_get(mail, "remoteImagesSec")));
    TEST_ASSERT_EQUAL_INT(250, (int)json_integer_value(json_object_get(mail, "readingWpm")));
    TEST_ASSERT_EQUAL_INT(1000, (int)json_integer_value(json_object_get(mail, "markReadMs")));
    json_decref(root);

    root = call_reply("prefs.set",
                      "{\"mail\":{\"remoteImageMb\":12,\"remoteImageCount\":40,\"remoteImagesMb\":30,"
                      "\"remoteImageSec\":4,\"remoteImagesSec\":10,\"readingWpm\":300,\"markReadMs\":0}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    mail = json_object_get(json_object_get(root, "data"), "mail");
    TEST_ASSERT_EQUAL_INT(12, (int)json_integer_value(json_object_get(mail, "remoteImageMb")));
    TEST_ASSERT_EQUAL_INT(40, (int)json_integer_value(json_object_get(mail, "remoteImageCount")));
    TEST_ASSERT_EQUAL_INT(30, (int)json_integer_value(json_object_get(mail, "remoteImagesMb")));
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(mail, "remoteImageSec")));
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(mail, "remoteImagesSec")));
    TEST_ASSERT_EQUAL_INT(300, (int)json_integer_value(json_object_get(mail, "readingWpm")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(mail, "markReadMs")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{\"cssExtra\":[\"gap\"]}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    mail = json_object_get(json_object_get(root, "data"), "mail");
    TEST_ASSERT_EQUAL_INT(12, (int)json_integer_value(json_object_get(mail, "remoteImageMb")));
    TEST_ASSERT_EQUAL_INT(40, (int)json_integer_value(json_object_get(mail, "remoteImageCount")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"mail\":{\"remoteImageMb\":0}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImageMb\":21}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImageCount\":1001}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImagesMb\":101}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImageSec\":17}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImagesSec\":41}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"readingWpm\":49}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"readingWpm\":1001}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"markReadMs\":-1}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"markReadMs\":60001}}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("prefs.set", "{\"mail\":{\"remoteImageMb\":\"no\"}}");
    assert_call_error(root, "bad_args", "integer");
    json_decref(root);
    pavillion_stop();

    missing = replace_once(k_default_profile,
                           "      \"cssExtra\": [],\n      \"remoteImageMb\": 10,\n"
                           "      \"remoteImageCount\": 500,\n      \"remoteImagesMb\": 50,\n"
                           "      \"remoteImageSec\": 8,\n      \"remoteImagesSec\": 20,\n"
                           "      \"readingWpm\": 250,\n      \"markReadMs\": 1000,\n"
                           "      \"composeFormat\": \"html\"\n",
                           "      \"cssExtra\": []\n");
    TEST_ASSERT_NOT_NULL(missing);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_profile_parse(missing, &profile, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(1, profile->cache_filled);
    TEST_ASSERT_EQUAL_INT(10, profile->remote_image_mb);
    TEST_ASSERT_EQUAL_INT(500, profile->remote_image_count);
    TEST_ASSERT_EQUAL_INT(50, profile->remote_images_mb);
    TEST_ASSERT_EQUAL_INT(8, profile->remote_image_sec);
    TEST_ASSERT_EQUAL_INT(20, profile->remote_images_sec);
    TEST_ASSERT_EQUAL_INT(250, profile->reading_wpm);
    TEST_ASSERT_EQUAL_INT(1000, profile->mark_read_ms);
    pav_profile_free(profile);
    free(missing);
}


void test_prefs_sync_caps(void) {
    json_t *root;
    json_t *sync;
    int server = 0;
    int account = 0;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("prefs.get", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    sync = json_object_get(json_object_get(root, "data"), "sync");
    TEST_ASSERT_EQUAL_INT(6, (int)json_integer_value(json_object_get(sync, "maxInFlightPerServer")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(sync, "maxInFlightPerAccount")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"sync\":{\"maxInFlightPerServer\":8,\"maxInFlightPerAccount\":9}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    sync = json_object_get(json_object_get(root, "data"), "sync");
    TEST_ASSERT_EQUAL_INT(8, (int)json_integer_value(json_object_get(sync, "maxInFlightPerServer")));
    TEST_ASSERT_EQUAL_INT(8, (int)json_integer_value(json_object_get(sync, "maxInFlightPerAccount")));
    json_decref(root);
    pav_net_flight_caps(&server, &account);
    TEST_ASSERT_EQUAL_INT(8, server);
    TEST_ASSERT_EQUAL_INT(8, account);

    root = call_reply("prefs.set", "{\"sync\":{\"maxInFlightPerAccount\":40}}");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);
    pavillion_stop();
    pav_net_set_flight_caps(PAV_NET_PER_SERVER_CAP, PAV_NET_PER_ACCOUNT_CAP);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_prefs_round_trip_clamp_and_mask);
    RUN_TEST(test_missing_ui_is_inserted);
    RUN_TEST(test_ui_blob_round_trip);
    RUN_TEST(test_profile_migrates_old_zoom_into_ui);
    RUN_TEST(test_kit_and_icons_read_after_start);
    RUN_TEST(test_kit_and_icons_apply_round_trip);
    RUN_TEST(test_cfg_str_defaults_and_rejects_wrong_type);
    RUN_TEST(test_cfg_num_range_clamps_and_steps);
    RUN_TEST(test_cfg_int_range_clamps_and_steps);
    RUN_TEST(test_cfg_bool_defaults_and_rejects_wrong_type);
    RUN_TEST(test_cfg_enum_rejects_unknown);
    RUN_TEST(test_cfg_obj_and_at_do_not_replace_or_create);
    RUN_TEST(test_profile_read_kit_skips_zoom_window);
    RUN_TEST(test_profile_write_is_atomic);
    RUN_TEST(test_prefs_set_log_level);
    RUN_TEST(test_index_log_level_and_prefs_saved);
    RUN_TEST(test_prefs_cache_round_trip);
    RUN_TEST(test_profile_mail_css_extra_fill);
    RUN_TEST(test_prefs_mail_css_extra);
    RUN_TEST(test_prefs_mail_load_caps);
    RUN_TEST(test_prefs_sync_caps);
    return UNITY_END();
}
