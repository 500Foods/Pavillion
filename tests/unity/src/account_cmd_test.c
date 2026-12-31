#include "harness.h"
#include "unity.h"


void test_account_test_reports_caps(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    json_t *args;
    json_t *data = NULL;
    PavError err;
    int rc;
    char *text;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    {
        char session_url[512];
        snprintf(session_url, sizeof(session_url), "%s/jmap/session?contacts=1", url);
        args = json_object();
        TEST_ASSERT_NOT_NULL(args);
        json_object_set_new(args, "sessionUrl", json_string(session_url));
        json_object_set_new(args, "username", json_string("andrew@test-a.local"));
        json_object_set_new(args, "auth", json_string("basic"));
        json_object_set_new(args, "secret", json_string("testpassword"));
        json_object_set_new(args, "caFile", json_string(ca));
    }
    memset(&err, 0, sizeof(err));
    rc = pav_account_test(args, &data, &err);
    json_decref(args);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "account.test must succeed against fixture");
    TEST_ASSERT_NOT_NULL(data);
    if (data != NULL) {
        TEST_ASSERT_TRUE_MESSAGE(json_is_true(json_object_get(data, "ok")),
                                 "ok must be true");
        {
            json_t *caps = json_object_get(data, "capabilities");
            TEST_ASSERT_TRUE_MESSAGE(caps != NULL && json_is_array(caps),
                                     "capabilities must be an array");
            if (caps != NULL) {
                size_t n = json_array_size(caps);
                size_t i;
                int has_mail = 0, has_submission = 0, has_contacts = 0,
                    has_calendars = 0, has_tasks = 0, has_github = 0, has_files = 0;
                for (i = 0; i < n; i++) {
                    const char *c = json_string_value(json_array_get(caps, i));
                    if (c != NULL) {
                        if (strcmp(c, "mail") == 0) has_mail = 1;
                        else if (strcmp(c, "submission") == 0) has_submission = 1;
                        else if (strcmp(c, "contacts") == 0) has_contacts = 1;
                        else if (strcmp(c, "calendars") == 0) has_calendars = 1;
                        else if (strcmp(c, "tasks") == 0) has_tasks = 1;
                        else if (strcmp(c, "github") == 0) has_github = 1;
                        else if (strcmp(c, "files") == 0) has_files = 1;
                    }
                }
                TEST_ASSERT_TRUE_MESSAGE(has_mail, "capabilities must include mail");
                TEST_ASSERT_TRUE_MESSAGE(has_submission, "capabilities must include submission");
                TEST_ASSERT_TRUE_MESSAGE(has_contacts, "capabilities must include contacts");
                TEST_ASSERT_TRUE_MESSAGE(has_calendars, "capabilities must include calendars");
                TEST_ASSERT_TRUE_MESSAGE(has_files, "filenode must yield files");
                TEST_ASSERT_FALSE_MESSAGE(has_tasks, "capabilities must NOT include tasks");
                TEST_ASSERT_FALSE_MESSAGE(has_github, "capabilities must NOT include github");
            }
        }
        text = json_dumps(data, JSON_COMPACT);
        TEST_ASSERT_NOT_NULL(text);
        TEST_ASSERT_NULL_MESSAGE(strstr(text, "VTODO"), "capabilities must NOT include VTODO");
        free(text);
    }
    json_decref(data);
}


void test_account_test_bad_password(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char auth_url[512];
    json_t *args;
    json_t *data = NULL;
    PavError err;
    int rc;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    snprintf(auth_url, sizeof(auth_url), "%s/jmap/session?error=401", url);
    args = json_object();
    TEST_ASSERT_NOT_NULL(args);
    json_object_set_new(args, "sessionUrl", json_string(auth_url));
    json_object_set_new(args, "username", json_string("andrew@test-a.local"));
    json_object_set_new(args, "auth", json_string("basic"));
    json_object_set_new(args, "secret", json_string("wrongpassword"));
    json_object_set_new(args, "caFile", json_string(ca));

    memset(&err, 0, sizeof(err));
    rc = pav_account_test(args, &data, &err);
    json_decref(args);
    TEST_ASSERT_NOT_EQUAL_INT_MESSAGE(0, rc, "bad password must fail");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("auth", err.code, "error must be auth code");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("credentials rejected", err.message, "error must say credentials rejected");
    json_decref(data);
}


void test_account_test_relative_redirect(void) {
    json_t *data = NULL;
    PavError err;
    int rc = fixture_account_test("/rel/well-known", &data, &err);

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    TEST_ASSERT_NOT_NULL(data);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "ok")));
    TEST_ASSERT_TRUE_MESSAGE(json_array_size(json_object_get(data, "capabilities")) > 0,
                             "a relative 307 must reach the session and its capabilities");
    json_decref(data);
}


void test_account_test_early_failure_not_ok(void) {
    json_t *data = NULL;
    PavError err;
    char *reply;
    json_t *parsed;
    int rc = fixture_account_test("/rel/insecure", &data, &err);

    TEST_ASSERT_NOT_EQUAL_MESSAGE(0, rc, "a redirect to http:// must fail, not return ok without data");
    TEST_ASSERT_NULL(data);
    TEST_ASSERT_EQUAL_STRING("server", err.code);
    TEST_ASSERT_NOT_NULL(strstr(err.message, "not https"));
    json_decref(data);

    /* Through the dispatcher the reply is not-ok, never {ok:true,data:null}. */
    {
        const char *url = getenv("PAV_FIXTURE_URL");
        char argsj[1024];
        snprintf(argsj, sizeof(argsj),
                 "{\"sessionUrl\":\"%s/rel/insecure\",\"username\":\"andrew@test-a.local\","
                 "\"auth\":\"basic\",\"secret\":\"testpassword\",\"caFile\":\"%s\"}",
                 url, getenv("PAV_FIXTURE_CA"));
        parsed = json_loads(argsj, 0, NULL);
        TEST_ASSERT_NOT_NULL(parsed);
        reply = pav_dispatch_reply("account.test", parsed);
        json_decref(parsed);
        TEST_ASSERT_NOT_NULL(reply);
        parsed = json_loads(reply, 0, NULL);
        free(reply);
        TEST_ASSERT_NOT_NULL(parsed);
        TEST_ASSERT_TRUE(json_is_false(json_object_get(parsed, "ok")));
        TEST_ASSERT_EQUAL_STRING("server",
            json_string_value(json_object_get(json_object_get(parsed, "error"), "code")));
        json_decref(parsed);
    }
}

void test_account_test_html_is_server_error(void) {
    json_t *data = NULL;
    PavError err;
    int rc = fixture_account_test("/html", &data, &err);

    TEST_ASSERT_NOT_EQUAL_INT(0, rc);
    TEST_ASSERT_NULL(data);
    TEST_ASSERT_EQUAL_STRING("server", err.code);
    TEST_ASSERT_EQUAL_STRING("the server returned a web page, not a JMAP session (check the URL)",
                             err.message);
}


void test_account_test_drops_auth_across_hosts(void) {
    json_t *data = NULL;
    PavError err;
    /* 127.0.0.1 -> localhost: the fixture answers 400 if Authorization arrives. */
    int rc = fixture_account_test("/xhost", &data, &err);

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(data, "ok")));
    json_decref(data);
}


void test_account_discover_config_urls(void) {
    char out[2048];
    const char *autoconfig =
        "<?xml version=\"1.0\"?>\n"
        "<clientConfig>\n"
        "  <!-- <incomingServer type=\"jmap\"><url>https://no.example/.well-known/jmap</url></incomingServer> -->\n"
        "  <incomingServer type=\"imap\">\n"
        "    <url>https://mail.example.com/jmap/session</url>\n"
        "  </incomingServer>\n"
        "  <x:incomingServer type='JMAP'>\n"
        "    <x:url><![CDATA[https://jmap.example.com/.well-known/jmap?a=1&amp;b=2]]></x:url>\n"
        "  </x:incomingServer>\n"
        "</clientConfig>\n";
    const char *imap_only =
        "<clientConfig><incomingServer type=\"imap\">"
        "<hostname>mail.example.com</hostname></incomingServer></clientConfig>";
    const char *autodiscover =
        "<Autodiscover><Response><Account>"
        "<Protocol><Type>IMAP</Type><Server>mail.example.com</Server></Protocol>"
        "<Protocol><Type> jmap </Type><Server>jmap.example.com.</Server></Protocol>"
        "</Account></Response></Autodiscover>";
    const char *autodiscover_url =
        "<Protocol><Type>JMAP</Type>"
        "<Server>https://jmap.example.com/jmap/session</Server></Protocol>";
    const char *smtp_only =
        "<Protocol><Type>SMTP</Type><Server>mail.example.com</Server></Protocol>";

    TEST_ASSERT_EQUAL_INT(0, pav_account_autoconfig_jmap_url(autoconfig, strlen(autoconfig), out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("https://jmap.example.com/.well-known/jmap?a=1&b=2", out);
    TEST_ASSERT_NOT_EQUAL_INT(0, pav_account_autoconfig_jmap_url(imap_only, strlen(imap_only), out, sizeof(out)));

    TEST_ASSERT_EQUAL_INT(0, pav_account_autodiscover_jmap_url(autodiscover, strlen(autodiscover), out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("https://jmap.example.com/.well-known/jmap", out);
    TEST_ASSERT_EQUAL_INT(0, pav_account_autodiscover_jmap_url(autodiscover_url, strlen(autodiscover_url), out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("https://jmap.example.com/jmap/session", out);
    TEST_ASSERT_NOT_EQUAL_INT(0, pav_account_autodiscover_jmap_url(smtp_only, strlen(smtp_only), out, sizeof(out)));

    {
        PavMailEndpoint imap;
        PavMailEndpoint smtp;
        const char *servers =
            "<clientConfig>"
            "<incomingServer type=\"imap\">"
            "<hostname>imap.example.com</hostname><port>993</port><socketType>SSL</socketType>"
            "</incomingServer>"
            "<incomingServer type=\"imap\">"
            "<hostname>later.example.com</hostname><port>143</port><socketType>STARTTLS</socketType>"
            "</incomingServer>"
            "<outgoingServer type=\"smtp\">"
            "<hostname>plain.example.com</hostname><port>25</port><socketType>plain</socketType>"
            "</outgoingServer>"
            "<outgoingServer type=\"smtp\">"
            "<hostname>smtp.example.com</hostname><port>587</port><socketType>STARTTLS</socketType>"
            "</outgoingServer>"
            "</clientConfig>";
        const char *auto_xml =
            "<Autodiscover><Response><Account>"
            "<Protocol><Type>IMAP</Type><Server>imap.example.com</Server><Port>993</Port><SSL>on</SSL></Protocol>"
            "<Protocol><Type>SMTP</Type><Server>smtp.example.com</Server><Port>10587</Port><SSL>on</SSL></Protocol>"
            "<Protocol><Type>SMTP</Type><Server>clear.example.com</Server><Port>25</Port><SSL>off</SSL></Protocol>"
            "</Account></Response></Autodiscover>";

        TEST_ASSERT_EQUAL_INT(0, pav_account_autoconfig_mail(servers, strlen(servers), out, sizeof(out), &imap, &smtp));
        TEST_ASSERT_EQUAL_STRING("imap.example.com", imap.host);
        TEST_ASSERT_EQUAL_INT(993, imap.port);
        TEST_ASSERT_EQUAL_STRING("ssl", imap.security);
        TEST_ASSERT_EQUAL_STRING("smtp.example.com", smtp.host);
        TEST_ASSERT_EQUAL_INT(587, smtp.port);
        TEST_ASSERT_EQUAL_STRING("starttls", smtp.security);
        TEST_ASSERT_EQUAL_INT(0, pav_account_autodiscover_mail(auto_xml, strlen(auto_xml), NULL, 0, &imap, &smtp));
        TEST_ASSERT_EQUAL_STRING("imap.example.com", imap.host);
        TEST_ASSERT_EQUAL_STRING("ssl", imap.security);
        TEST_ASSERT_EQUAL_STRING("smtp.example.com", smtp.host);
        TEST_ASSERT_EQUAL_INT(10587, smtp.port);
        TEST_ASSERT_EQUAL_STRING("ssl", smtp.security);
    }
}


void test_account_discover_imap_srv(void) {
    json_t *data = NULL;
    json_t *imap;
    PavError err;
    int rc;

    pav_platform_fake_set_srv("_imaps._tcp.localhost", "mail.localhost.", 993);
    pav_account_discover_set_port(1);
    rc = run_discover("a@localhost", &data, &err);
    pav_account_discover_set_port(0);
    pav_platform_fake_set_srv(NULL, NULL, 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    TEST_ASSERT_NULL(json_object_get(data, "sessionUrl"));
    TEST_ASSERT_NULL(json_object_get(data, "smtp"));
    TEST_ASSERT_EQUAL_STRING("srv", json_string_value(json_object_get(data, "via")));
    TEST_ASSERT_EQUAL_STRING("a@localhost", json_string_value(json_object_get(data, "username")));
    imap = json_object_get(data, "imap");
    TEST_ASSERT_NOT_NULL(imap);
    TEST_ASSERT_EQUAL_STRING("mail.localhost", json_string_value(json_object_get(imap, "host")));
    TEST_ASSERT_EQUAL_INT(993, (int)json_integer_value(json_object_get(imap, "port")));
    TEST_ASSERT_EQUAL_STRING("ssl", json_string_value(json_object_get(imap, "security")));
    json_decref(data);
}


void test_account_discover_srv(void) {
    json_t *data;
    PavError err;
    char want[128];
    int rc;

    pav_platform_fake_set_srv("_jmap._tcp.test-a.local", "localhost.", fixture_port());
    rc = run_discover("andrew@Test-A.local", &data, &err);
    pav_platform_fake_set_srv(NULL, NULL, 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    snprintf(want, sizeof(want), "https://localhost:%d/jmap/session", fixture_port());
    TEST_ASSERT_EQUAL_STRING(want, json_string_value(json_object_get(data, "sessionUrl")));
    snprintf(want, sizeof(want), "https://localhost:%d/jmap/api", fixture_port());
    TEST_ASSERT_EQUAL_STRING(want, json_string_value(json_object_get(data, "apiUrl")));
    TEST_ASSERT_EQUAL_STRING("srv", json_string_value(json_object_get(data, "via")));
    TEST_ASSERT_EQUAL_STRING("andrew@Test-A.local", json_string_value(json_object_get(data, "username")));
    json_decref(data);
}


void test_account_discover_well_known_fallback(void) {
    json_t *data;
    PavError err;
    char want[128];
    int rc;

    /* The SRV target refuses connections, so discovery falls back. */
    pav_platform_fake_set_srv("_jmap._tcp.localhost", "127.0.0.1", 1);
    pav_account_discover_set_port(fixture_port());
    rc = run_discover("andrew@localhost", &data, &err);
    pav_account_discover_set_port(0);
    pav_platform_fake_set_srv(NULL, NULL, 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, err.message);
    snprintf(want, sizeof(want), "https://localhost:%d/jmap/session", fixture_port());
    TEST_ASSERT_EQUAL_STRING(want, json_string_value(json_object_get(data, "sessionUrl")));
    snprintf(want, sizeof(want), "https://localhost:%d/jmap/api", fixture_port());
    TEST_ASSERT_EQUAL_STRING(want, json_string_value(json_object_get(data, "apiUrl")));
    TEST_ASSERT_EQUAL_STRING("well-known", json_string_value(json_object_get(data, "via")));
    json_decref(data);
}


void test_account_discover_errors(void) {
    json_t *data;
    PavError err;

    TEST_ASSERT_NOT_EQUAL_INT(0, run_discover("no-at-sign", &data, &err));
    TEST_ASSERT_EQUAL_STRING("bad_args", err.code);
    TEST_ASSERT_NOT_EQUAL_INT(0, run_discover("a@bad_domain!", &data, &err));
    TEST_ASSERT_EQUAL_STRING("bad_args", err.code);
    pav_account_discover_set_port(1); /* nothing listens: not_found, no network */
    TEST_ASSERT_NOT_EQUAL_INT(0, run_discover("a@localhost", &data, &err));
    pav_account_discover_set_port(0);
    TEST_ASSERT_EQUAL_STRING("not_found", err.code);
    TEST_ASSERT_NULL(data);
}


/* K Lock: a password, typed or saved, and its Basic form reach no log line
   at any level (log.db keeps every level). */
void test_password_never_logged(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char body[1024];
    char dbpath[200];
    json_t *root;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    snprintf(body, sizeof(body),
             "{\"kind\":\"jmap\",\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"u\","
             "\"secret\":\"Zq9-unique-pw\",\"id\":\"pw\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.update", "{\"id\":\"pw\",\"patch\":{\"secret\":\"Zq9-unique-pw\"}}");
    json_decref(root);
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"u\",\"id\":\"pw\",\"secret\":\"\",\"caFile\":\"%s\"}",
             url, ca);
    root = call_reply("account.test", body);
    json_decref(root);
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap?error=401\",\"username\":\"u\",\"secret\":\"Zq9-unique-pw\",\"caFile\":\"%s\"}",
             url, ca);
    root = call_reply("account.test", body);
    json_decref(root);
    pavillion_stop();
    pav_log_thread_shutdown();
    TEST_ASSERT_TRUE(snprintf(dbpath, sizeof(dbpath), "%s/default.log.db", g_cfg_dir) < (int)sizeof(dbpath));
    TEST_ASSERT_TRUE(db_count(dbpath, "account.test") > 0);
    TEST_ASSERT_EQUAL_INT64(0, db_count(dbpath, "Zq9-unique-pw"));
    TEST_ASSERT_EQUAL_INT64(0, db_count(dbpath, "dTpacTktdW5pcXVlLXB3"));
}


void test_account_test_uses_saved_secret(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char body[1024];
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    snprintf(body, sizeof(body),
             "{\"kind\":\"jmap\",\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"andrew@test-a.local\","
             "\"secret\":\"testpassword\",\"id\":\"saved\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);

    /* Blank password plus id: the saved secret is used. */
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"andrew@test-a.local\","
             "\"id\":\"saved\",\"secret\":\"\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.test", body);
    assert_ok(root);
    json_decref(root);

    /* A typed secret still wins over the saved one. */
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap?error=401\",\"username\":\"andrew@test-a.local\","
             "\"id\":\"saved\",\"secret\":\"typed\",\"caFile\":\"%s\"}", url, ca);
    root = call_reply("account.test", body);
    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    json_decref(root);

    /* An unknown id is not_found; no id and no secret is bad_args. */
    snprintf(body, sizeof(body),
             "{\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"u\",\"id\":\"nope\"}", url);
    root = call_reply("account.test", body);
    TEST_ASSERT_EQUAL_STRING("not_found",
        json_string_value(json_object_get(json_object_get(root, "error"), "code")));
    json_decref(root);
    snprintf(body, sizeof(body), "{\"sessionUrl\":\"%s/.well-known/jmap\",\"username\":\"u\"}", url);
    root = call_reply("account.test", body);
    TEST_ASSERT_EQUAL_STRING("bad_args",
        json_string_value(json_object_get(json_object_get(root, "error"), "code")));
    json_decref(root);
    pavillion_stop();
}


void test_account_test_bad_args(void) {
    json_t *args;
    json_t *data = NULL;
    PavError err;
    int rc;

    memset(&err, 0, sizeof(err));

    args = json_object();
    TEST_ASSERT_NOT_NULL(args);
    rc = pav_account_test(args, &data, &err);
    TEST_ASSERT_NOT_EQUAL_INT(0, rc);
    TEST_ASSERT_EQUAL_STRING("bad_args", err.code);
    pavillion_free(NULL);
    json_decref(args);

    args = json_object();
    json_object_set_new(args, "sessionUrl", json_string("http://insecure.example/.well-known/jmap"));
    json_object_set_new(args, "username", json_string("user"));
    json_object_set_new(args, "secret", json_string("pass"));
    memset(&err, 0, sizeof(err));
    rc = pav_account_test(args, &data, &err);
    TEST_ASSERT_NOT_EQUAL_INT(0, rc);
    TEST_ASSERT_EQUAL_STRING("bad_args", err.code);
    json_decref(args);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_account_test_reports_caps);
    RUN_TEST(test_account_test_bad_password);
    RUN_TEST(test_account_test_relative_redirect);
    RUN_TEST(test_account_test_early_failure_not_ok);
    RUN_TEST(test_account_test_html_is_server_error);
    RUN_TEST(test_account_test_drops_auth_across_hosts);
    RUN_TEST(test_account_discover_config_urls);
    RUN_TEST(test_account_discover_imap_srv);
    RUN_TEST(test_account_discover_srv);
    RUN_TEST(test_account_discover_well_known_fallback);
    RUN_TEST(test_account_discover_errors);
    RUN_TEST(test_password_never_logged);
    RUN_TEST(test_account_test_uses_saved_secret);
    RUN_TEST(test_account_test_bad_args);
    return UNITY_END();
}
