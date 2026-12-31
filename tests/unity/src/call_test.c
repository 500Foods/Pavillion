#include "harness.h"
#include "unity.h"


void test_call_unknown_command(void) {
    json_t *root = NULL;

    TEST_ASSERT_EQUAL_INT(-1, pavillion_call("system.status", "{}", NULL));
    root = call_reply("system.status", "{}");
    assert_call_error(root, "not_ready", "not running");
    json_decref(root);

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("no.such", "{}");
    assert_call_error(root, "bad_args", "no.such");
    json_decref(root);
    root = call_reply("NOPE", "{}");
    assert_call_error(root, "bad_args", "invalid command");
    json_decref(root);
}


void test_call_bad_args(void) {
    json_t *root;
    char big[2002];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    root = call_reply("system.status", "[]");
    assert_call_error(root, "bad_args", "not an object");
    json_decref(root);
    root = call_reply("system.status", "null");
    assert_call_error(root, "bad_args", "not an object");
    json_decref(root);
    root = call_reply("system.status", "{\"extra\":1}");
    assert_call_error(root, "bad_args", "extra");
    json_decref(root);
    root = call_reply("prefs.set", "{}");
    assert_call_error(root, "bad_args", "nothing to save");
    json_decref(root);
    root = call_reply("prefs.set", "{\"nope\":1}");
    assert_call_error(root, "bad_args", "nope");
    json_decref(root);
    root = call_reply("prefs.set", "{\"windowWidth\":100}");
    assert_call_error(root, "bad_args", "out of range");
    json_decref(root);
    root = call_reply("log.client", "{\"subsystem\":\"UI\",\"level\":\"info\",\"message\":\"x\"}");
    assert_call_error(root, "bad_args", "subsystem");
    json_decref(root);

    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    {
        char args[2100];

        snprintf(args, sizeof(args),
                 "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"%s\"}", big);
        root = call_reply("log.client", args);
        assert_call_error(root, "too_large", "too large");
        json_decref(root);
    }
}


void test_call_status_roundtrip(void) {
    json_t *root;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("system.status", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("Default", json_string_value(json_object_get(data, "profileName")));
    TEST_ASSERT_EQUAL_STRING("default", json_string_value(json_object_get(data, "profileId")));
    TEST_ASSERT_EQUAL_STRING("ready", json_string_value(json_object_get(data, "state")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(data, "error")));
    TEST_ASSERT_TRUE(json_is_boolean(json_object_get(data, "debug")));
    TEST_ASSERT_TRUE(json_is_boolean(json_object_get(data, "selftest")));
    json_decref(root);

    root = call_reply("prefs.get", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("America/Vancouver", json_string_value(json_object_get(data, "timezone")));
    TEST_ASSERT_EQUAL_STRING("system", json_string_value(json_object_get(data, "theme")));
    TEST_ASSERT_EQUAL_STRING("system", json_string_value(json_object_get(data, "chrome")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "windowMaximized")));
    TEST_ASSERT_EQUAL_INT(1200, (int)json_integer_value(json_object_get(data, "windowWidth")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "windowX")));
    json_decref(root);
}


void test_call_version_roundtrip(void) {
    json_t *root;
    json_t *data;
    const char *version;
    const char *release;
    const char *os;
    const char *arch;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("system.version", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(PAVILLION_API_VERSION, (int)json_integer_value(json_object_get(data, "apiVersion")));
    version = json_string_value(json_object_get(data, "version"));
    release = json_string_value(json_object_get(data, "releaseDate"));
    os = json_string_value(json_object_get(data, "os"));
    arch = json_string_value(json_object_get(data, "arch"));
    TEST_ASSERT_NOT_NULL(version);
    TEST_ASSERT_NOT_NULL(release);
    TEST_ASSERT_NOT_NULL(os);
    TEST_ASSERT_NOT_NULL(arch);
    TEST_ASSERT_TRUE(version[0] == '0' && version[1] == '.');
    TEST_ASSERT_EQUAL_INT(10, (int)strlen(release));
    TEST_ASSERT_EQUAL_CHAR('-', release[4]);
    TEST_ASSERT_EQUAL_CHAR('-', release[7]);
    TEST_ASSERT_TRUE(os[0] != '\0');
    TEST_ASSERT_TRUE(arch[0] != '\0');
    json_decref(root);

    root = call_reply("system.version", "{\"extra\":1}");
    assert_call_error(root, "bad_args", "extra");
    json_decref(root);
}


void test_call_prefs_ui_and_log(void) {
    json_t *root;
    json_t *data;
    json_t *zoom;
    char *text;
    char path[160];

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    root = call_reply("prefs.ui.get", "{}");
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(320, (int)json_integer_value(json_object_get(json_object_get(data, "nav"), "width")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"theme\":\"light\",\"windowWidth\":900}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("light", json_string_value(json_object_get(data, "theme")));
    TEST_ASSERT_EQUAL_INT(900, (int)json_integer_value(json_object_get(data, "windowWidth")));
    TEST_ASSERT_EQUAL_STRING("America/Vancouver", json_string_value(json_object_get(data, "timezone")));
    json_decref(root);

    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    {
        FILE *f = fopen(path, "rb");
        long n;
        char *buf;

        TEST_ASSERT_NOT_NULL(f);
        TEST_ASSERT_EQUAL_INT(0, fseek(f, 0, SEEK_END));
        n = ftell(f);
        TEST_ASSERT_TRUE(n > 0);
        rewind(f);
        buf = calloc((size_t)n + 1, 1);
        TEST_ASSERT_NOT_NULL(buf);
        TEST_ASSERT_EQUAL_INT((int)n, (int)fread(buf, 1, (size_t)n, f));
        fclose(f);
        TEST_ASSERT_NOT_NULL(strstr(buf, "\"theme\": \"light\""));
        TEST_ASSERT_NOT_NULL(strstr(buf, "\"width\": 900"));
        free(buf);
    }

    root = call_reply("prefs.ui.set", "{\"zoom\":{\"shell\":1.5}}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    zoom = json_object_get(data, "zoom");
    TEST_ASSERT_TRUE(json_is_number(json_object_get(zoom, "shell")));
    TEST_ASSERT_TRUE(json_real_value(json_object_get(zoom, "shell")) > 1.49);
    TEST_ASSERT_NULL(json_object_get(data, "nav"));
    json_decref(root);

    root = call_reply("prefs.ui.set", "{\"password\":\"nope\"}");
    assert_call_error(root, "forbidden", "password");
    json_decref(root);

    root = call_reply("log.client",
                      "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"line-one\\nline-two\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_TRUE(json_is_object(json_object_get(root, "data")));
    json_decref(root);
    text = read_log();
    TEST_ASSERT_NOT_NULL(strstr(text, " ui  line-one\xE2\x8E\xAAline-two"));
    free(text);
}


void test_event_delivered_off_core_thread(void) {
    struct timespec ts;
    int rc;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_event_post("core.state", "{\"state\":\"ready\"}"));
    TEST_ASSERT_TRUE(pav_event_dropped() >= 1);

    memset(&g_ev_got, 0, sizeof(g_ev_got));
    g_ev_caller = pthread_self();
    pav_on_event(ev_test_cb, &g_ev_got);
    TEST_ASSERT_EQUAL_INT(0, pav_event_post("core.state", "{\"state\":\"ready\"}"));

    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!g_ev_got.hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(NULL, NULL);

    TEST_ASSERT_EQUAL_INT(1, g_ev_got.hit);
    TEST_ASSERT_EQUAL_INT(0, g_ev_got.on_core);
    TEST_ASSERT_EQUAL_INT(0, g_ev_got.same_as_caller);
    TEST_ASSERT_EQUAL_STRING("core.state", g_ev_got.name);
    TEST_ASSERT_EQUAL_STRING("{\"state\":\"ready\"}", g_ev_got.json);
}


void test_api_md_lists_every_command(void) {
    FILE *f;
    char line[2048];
    char version[64];
    char heading[API_NAME_LEN];
    int in_commands = 0;
    int have = 0;
    int state_seen = 0;
    int state_real = 0;
    int saw_version = 0;
    int i;
    int count;

    f = fopen("docs/API.md", "rb");
    TEST_ASSERT_NOT_NULL(f);
    g_api_real_n = 0;
    g_api_plan_n = 0;
    heading[0] = '\0';
    snprintf(version, sizeof(version), "API version: %d", PAVILLION_API_VERSION);

    while (fgets(line, sizeof(line), f) != NULL) {
        if (strlen(line) == sizeof(line) - 1 && strchr(line, '\n') == NULL) {
            TEST_FAIL_MESSAGE("docs/API.md line is too long for the test reader");
        }
        rstrip(line);
        if (strcmp(line, version) == 0) {
            saw_version = 1;
        }
        if (strncmp(line, "### ", 4) == 0) {
            if (in_commands && have) {
                TEST_ASSERT_TRUE(state_seen);
                if (state_real) {
                    api_add(g_api_real, &g_api_real_n, heading);
                } else {
                    api_add(g_api_plan, &g_api_plan_n, heading);
                }
            }
            if (in_commands) {
                TEST_ASSERT_TRUE(strlen(line + 4) < API_NAME_LEN);
                memcpy(heading, line + 4, strlen(line + 4) + 1);
                have = 1;
                state_seen = 0;
                state_real = 0;
            }
            continue;
        }
        if (strncmp(line, "## ", 3) == 0) {
            if (in_commands && have) {
                TEST_ASSERT_TRUE(state_seen);
                if (state_real) {
                    api_add(g_api_real, &g_api_real_n, heading);
                } else {
                    api_add(g_api_plan, &g_api_plan_n, heading);
                }
                have = 0;
            }
            in_commands = strcmp(line, "## Commands") == 0;
            continue;
        }
        if (in_commands && have && strncmp(line, "State: ", 7) == 0) {
            TEST_ASSERT_FALSE(state_seen);
            if (strncmp(line, "State: real", 11) == 0) {
                state_real = 1;
            } else {
                TEST_ASSERT_TRUE(strncmp(line, "State: planned", 14) == 0);
                state_real = 0;
            }
            state_seen = 1;
        }
    }
    if (in_commands && have) {
        TEST_ASSERT_TRUE(state_seen);
        if (state_real) {
            api_add(g_api_real, &g_api_real_n, heading);
        } else {
            api_add(g_api_plan, &g_api_plan_n, heading);
        }
    }
    fclose(f);

    TEST_ASSERT_TRUE(saw_version);
    TEST_ASSERT_TRUE(g_api_plan_n > 0);
    qsort(g_api_real, (size_t)g_api_real_n, API_NAME_LEN, api_name_cmp);
    count = pav_command_count();
    TEST_ASSERT_EQUAL_INT(count, g_api_real_n);
    for (i = 0; i < count; i++) {
        const char *name = pav_command_name(i);

        TEST_ASSERT_NOT_NULL(name);
        if (i > 0) {
            TEST_ASSERT_TRUE(strcmp(pav_command_name(i - 1), name) < 0);
        }
        TEST_ASSERT_EQUAL_STRING(g_api_real[i], name);
        TEST_ASSERT_FALSE(api_has(g_api_plan, g_api_plan_n, name));
    }
    TEST_ASSERT_NULL(pav_command_name(-1));
    TEST_ASSERT_NULL(pav_command_name(count));
}


void test_api_md_lists_every_event(void) {
    static const char *const emitted[] = {
        "accounts.changed", "activity.changed", "cache.change", "link.clicked", "log.lines",
        "contacts.changed", "mail.mailboxes_changed", "mail.messages_changed", "queue.conflict", "sync.state",
        "watchdog.change"};
    FILE *f = fopen("docs/API.md", "rb");
    char line[2048];
    char heading[API_NAME_LEN] = "";
    int in_events = 0;
    int real = 0;
    size_t i;

    TEST_ASSERT_NOT_NULL(f);
    while (fgets(line, sizeof(line), f) != NULL) {
        rstrip(line);
        if (strncmp(line, "## ", 3) == 0) {
            in_events = strcmp(line, "## Events") == 0;
            continue;
        }
        if (in_events && strncmp(line, "### ", 4) == 0) {
            snprintf(heading, sizeof(heading), "%s", line + 4);
            continue;
        }
        if (in_events && strncmp(line, "State: real", 11) == 0) {
            int known = 0;

            for (i = 0; i < sizeof(emitted) / sizeof(emitted[0]); i++) {
                known |= strcmp(emitted[i], heading) == 0;
            }
            TEST_ASSERT_TRUE_MESSAGE(known, heading);
            real++;
        }
    }
    fclose(f);
    TEST_ASSERT_EQUAL_INT((int)(sizeof(emitted) / sizeof(emitted[0])), real);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_call_unknown_command);
    RUN_TEST(test_call_bad_args);
    RUN_TEST(test_call_status_roundtrip);
    RUN_TEST(test_call_version_roundtrip);
    RUN_TEST(test_call_prefs_ui_and_log);
    RUN_TEST(test_event_delivered_off_core_thread);
    RUN_TEST(test_api_md_lists_every_command);
    RUN_TEST(test_api_md_lists_every_event);
    return UNITY_END();
}
