#include "harness.h"
#include "unity.h"


void test_recorded_mailbox_get_replay(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char api[512];
    char *text;
    char *request = NULL;
    char *served = NULL;
    json_error_t jerr;
    json_t *file;
    json_t *args;
    json_t *result;
    json_t *list;
    json_t *wrapped = NULL;
    json_t *post = NULL;
    json_t *call;
    json_t *calls;
    char *wrapped_text = NULL;
    PavJmapResp resp;
    char err[256];
    size_t i;
    size_t n;
    int saw_inbox = 0;

    clear_email_overlay();
    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    text = slurp("tests/support/fixtures/mailbox-get.json");
    TEST_ASSERT_NOT_NULL_MESSAGE(text, "recorded Mailbox/get");
    TEST_ASSERT_NULL(strstr(text, "pavtest-pw"));
    TEST_ASSERT_NULL(strstr(text, "pavtest-admin"));
    TEST_ASSERT_NULL(strstr(text, "Authorization"));
    file = json_loads(text, 0, &jerr);
    free(text);
    TEST_ASSERT_NOT_NULL_MESSAGE(file, jerr.text);
    TEST_ASSERT_EQUAL_STRING("Mailbox/get", json_string_value(json_object_get(file, "method")));
    args = json_object_get(file, "arguments");
    result = json_object_get(file, "response");
    TEST_ASSERT_TRUE(json_is_object(args));
    TEST_ASSERT_TRUE(json_is_string(json_object_get(args, "accountId")));
    TEST_ASSERT_TRUE(json_string_value(json_object_get(args, "accountId"))[0] != '\0');
    TEST_ASSERT_TRUE(json_is_null(json_object_get(args, "ids")));
    TEST_ASSERT_TRUE(json_is_object(result));
    list = json_object_get(result, "list");
    TEST_ASSERT_TRUE(json_is_array(list));
    n = json_array_size(list);
    TEST_ASSERT_TRUE(n > 0);
    for (i = 0; i < n; i++) {
        json_t *box = json_array_get(list, i);
        json_t *id = json_object_get(box, "id");
        json_t *name = json_object_get(box, "name");
        json_t *parent = json_object_get(box, "parentId");
        json_t *role = json_object_get(box, "role");
        json_t *order = json_object_get(box, "sortOrder");
        json_t *total = json_object_get(box, "totalEmails");
        json_t *unread = json_object_get(box, "unreadEmails");
        json_t *subscribed = json_object_get(box, "isSubscribed");
        json_t *rights = json_object_get(box, "myRights");
        const char *role_text;

        TEST_ASSERT_TRUE(json_is_object(box));
        TEST_ASSERT_TRUE(json_is_string(id) && json_string_value(id)[0] != '\0');
        TEST_ASSERT_TRUE(json_is_string(name) && json_string_value(name)[0] != '\0');
        TEST_ASSERT_TRUE(parent == NULL || json_is_null(parent) || json_is_string(parent));
        TEST_ASSERT_TRUE(role == NULL || json_is_null(role) || json_is_string(role));
        TEST_ASSERT_TRUE(order == NULL || json_is_integer(order));
        TEST_ASSERT_TRUE(total == NULL || json_is_integer(total));
        TEST_ASSERT_TRUE(unread == NULL || json_is_integer(unread));
        TEST_ASSERT_TRUE(subscribed == NULL || json_is_boolean(subscribed));
        TEST_ASSERT_TRUE(rights == NULL || json_is_null(rights) || json_is_object(rights));
        role_text = json_string_value(role);
        if (role_text != NULL && strcmp(role_text, "inbox") == 0) {
            saw_inbox = 1;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(saw_inbox, "recorded mailboxes include an inbox");

    wrapped = json_pack("{s:[[s,O,s]], s:s}", "methodResponses", "Mailbox/get", result, "0", "sessionState", "rec");
    TEST_ASSERT_NOT_NULL(wrapped);
    wrapped_text = json_dumps(wrapped, JSON_COMPACT);
    json_decref(wrapped);
    TEST_ASSERT_NOT_NULL(wrapped_text);
    memset(&resp, 0, sizeof(resp));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_jmap_parse_response(wrapped_text, strlen(wrapped_text), &resp, err, sizeof(err)),
                                  err);
    free(wrapped_text);
    TEST_ASSERT_TRUE(resp.is_success);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(resp.method_responses));
    json_decref(resp.method_responses);

    call = json_pack("[s,O,s]", "Mailbox/get", args, "0");
    calls = json_array();
    post = json_object();
    TEST_ASSERT_TRUE(call != NULL && calls != NULL && post != NULL);
    TEST_ASSERT_EQUAL_INT(0, json_array_append_new(calls, call));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(post, "using",
                                                 json_pack("[s,s]", "urn:ietf:params:jmap:core", "urn:ietf:params:jmap:mail")));
    TEST_ASSERT_EQUAL_INT(0, json_object_set_new(post, "methodCalls", calls));
    request = json_dumps(post, JSON_COMPACT);
    json_decref(post);
    TEST_ASSERT_NOT_NULL(request);
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    {
        int post_rc = net_post_once(api, ca, request, &served, 8);

        free(request);
        TEST_ASSERT_EQUAL_INT(0, post_rc);
    }
    TEST_ASSERT_NOT_NULL(served);
    memset(&resp, 0, sizeof(resp));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_jmap_parse_response(served, strlen(served), &resp, err, sizeof(err)), err);
    free(served);
    TEST_ASSERT_TRUE(resp.is_success);
    {
        json_t *entry = json_array_get(resp.method_responses, 0);
        json_t *got = json_array_get(entry, 1);
        json_t *got_list = json_object_get(got, "list");

        TEST_ASSERT_EQUAL_STRING("Mailbox/get", json_string_value(json_array_get(entry, 0)));
        TEST_ASSERT_TRUE(json_is_array(got_list));
        TEST_ASSERT_EQUAL_INT((int)n, (int)json_array_size(got_list));
        for (i = 0; i < n; i++) {
            const char *want_id = json_string_value(json_object_get(json_array_get(list, i), "id"));
            const char *got_id = json_string_value(json_object_get(json_array_get(got_list, i), "id"));

            TEST_ASSERT_EQUAL_STRING(want_id, got_id);
        }
    }
    json_decref(resp.method_responses);
    json_decref(file);
}


/* The recorded Session is Stalwart's shape: the account id is the object
   key, and mail is under accountCapabilities. Sync collects a remote
   account only from the parsed id and capabilities. */
void test_recorded_session_keeps_mail_account(void) {
    char *text;
    char *body;
    json_error_t jerr;
    json_t *file;
    json_t *response;
    json_t *accounts;
    json_t *raw;
    json_t *caps;
    PavJmapSession sess;
    char err[256];
    size_t i;
    int found = 0;

    clear_email_overlay();
    text = slurp("tests/support/fixtures/session.json");
    TEST_ASSERT_NOT_NULL_MESSAGE(text, "recorded Session");
    TEST_ASSERT_NULL(strstr(text, "pavtest-pw"));
    TEST_ASSERT_NULL(strstr(text, "pavtest-admin"));
    TEST_ASSERT_NULL(strstr(text, "Authorization"));
    file = json_loads(text, 0, &jerr);
    free(text);
    TEST_ASSERT_NOT_NULL_MESSAGE(file, jerr.text);
    response = json_object_get(file, "response");
    TEST_ASSERT_TRUE(json_is_object(response));
    accounts = json_object_get(response, "accounts");
    TEST_ASSERT_TRUE(json_is_object(accounts));
    raw = json_object_get(accounts, "b");
    TEST_ASSERT_TRUE_MESSAGE(json_is_object(raw), "recorded account id is the key b");
    TEST_ASSERT_NULL_MESSAGE(json_object_get(raw, "id"), "Stalwart does not repeat the id");
    TEST_ASSERT_NULL(json_object_get(raw, "capabilities"));
    caps = json_object_get(raw, "accountCapabilities");
    TEST_ASSERT_TRUE(json_is_object(caps));
    TEST_ASSERT_NOT_NULL(json_object_get(caps, "urn:ietf:params:jmap:mail"));

    body = json_dumps(response, JSON_COMPACT);
    TEST_ASSERT_NOT_NULL(body);
    memset(&sess, 0, sizeof(sess));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_jmap_parse_session(body, strlen(body), &sess, err, sizeof(err)), err);
    free(body);
    TEST_ASSERT_NOT_NULL(sess.accounts);
    for (i = 0; i < json_array_size(sess.accounts); i++) {
        json_t *acct = json_array_get(sess.accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));
        json_t *got;

        if (id == NULL || strcmp(id, "b") != 0) {
            continue;
        }
        found = 1;
        got = json_object_get(acct, "capabilities");
        TEST_ASSERT_TRUE(json_is_object(got));
        TEST_ASSERT_NOT_NULL(json_object_get(got, "urn:ietf:params:jmap:mail"));
        TEST_ASSERT_EQUAL_STRING("andrew@test-a.local",
                                 json_string_value(json_object_get(acct, "name")));
    }
    TEST_ASSERT_TRUE_MESSAGE(found, "parsed session keeps account b");
    pav_jmap_session_free(&sess);

    /* The earlier fixture shape still parses: id and capabilities inside. */
    {
        const char *legacy =
            "{\"accounts\":{\"a1\":{\"id\":\"a1\",\"name\":\"Andrew\","
            "\"capabilities\":{\"urn:ietf:params:jmap:mail\":{}}}}}";

        memset(&sess, 0, sizeof(sess));
        err[0] = '\0';
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_jmap_parse_session(legacy, strlen(legacy), &sess, err, sizeof(err)), err);
        TEST_ASSERT_EQUAL_size_t(1, json_array_size(sess.accounts));
        TEST_ASSERT_EQUAL_STRING("a1",
                                 json_string_value(json_object_get(json_array_get(sess.accounts, 0), "id")));
        TEST_ASSERT_NOT_NULL(json_object_get(
            json_object_get(json_array_get(sess.accounts, 0), "capabilities"), "urn:ietf:params:jmap:mail"));
        pav_jmap_session_free(&sess);
    }
    json_decref(file);
}


void test_session_parse_stalwart(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char *body = NULL;
    PavJmapSession sess;
    char err[512];
    int rc;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    snprintf(session_url, sizeof(session_url), "%s/jmap/session?contacts=1", url);
    rc = net_get_once(session_url, ca, 200, &body, 5);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "fixture session GET must succeed 200");
    TEST_ASSERT_NOT_NULL(body);

    memset(&sess, 0, sizeof(sess));
    rc = pav_jmap_parse_session(body, strlen(body), &sess, err, sizeof(err));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "pav_jmap_parse_session must succeed");
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(sess.api_url, "/jmap/api"), "apiUrl must be parsed");
    {
        const char *pref = strstr(url, "/w/");

        if (pref != NULL) {
            TEST_ASSERT_NOT_NULL_MESSAGE(strstr(sess.api_url, pref),
                                         "apiUrl must keep the worker prefix");
            TEST_ASSERT_NOT_NULL_MESSAGE(strstr(sess.event_source_url, pref),
                                         "eventSourceUrl must keep the worker prefix");
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(sess.has_mail, "session must have mail capability");
    TEST_ASSERT_TRUE_MESSAGE(sess.has_submission, "session must have submission capability");
    TEST_ASSERT_TRUE_MESSAGE(sess.has_contacts, "session must have contacts capability");
    TEST_ASSERT_TRUE_MESSAGE(sess.has_calendars, "session must have calendars capability");
    TEST_ASSERT_TRUE_MESSAGE(sess.has_sieve == 0, "fixture must not advertise sieve");
    /* 2026-10-19: Stalwart advertises JMAP File Storage as ...:filenode. */
    TEST_ASSERT_TRUE_MESSAGE(sess.has_files, "filenode must map to files");
    TEST_ASSERT_TRUE_MESSAGE(sess.has_websocket == 0, "fixture must not advertise websocket");
    TEST_ASSERT_NOT_NULL_MESSAGE(sess.accounts, "session must have accounts array");
    TEST_ASSERT_TRUE_MESSAGE(json_array_size(sess.accounts) > 0, "accounts array must be non-empty");
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(sess.session_state, "state-1"), "sessionState must be parsed");
    pav_jmap_session_free(&sess);
    free(body);
}


void test_session_redirect_wellknown(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char wellknown_url[512];
    json_t *args;
    json_t *data = NULL;
    PavError err;
    int rc;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");

    snprintf(wellknown_url, sizeof(wellknown_url), "%s/.well-known/jmap", url);

    args = json_object();
    TEST_ASSERT_NOT_NULL(args);
    json_object_set_new(args, "sessionUrl", json_string(wellknown_url));
    json_object_set_new(args, "username", json_string("andrew@test-a.local"));
    json_object_set_new(args, "auth", json_string("basic"));
    json_object_set_new(args, "secret", json_string("testpassword"));
    json_object_set_new(args, "caFile", json_string(ca));

    memset(&err, 0, sizeof(err));
    rc = pav_account_test(args, &data, &err);
    json_decref(args);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, rc, "account.test must follow .well-known redirect");
    TEST_ASSERT_NOT_NULL(data);
    if (data != NULL) {
        TEST_ASSERT_TRUE_MESSAGE(json_is_true(json_object_get(data, "ok")),
                                 "ok must be true after following redirect");
        TEST_ASSERT_TRUE_MESSAGE(json_is_true(json_object_get(data, "has_mail")),
                                 "has_mail must be true after redirect");
    }
    json_decref(data);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_recorded_mailbox_get_replay);
    RUN_TEST(test_recorded_session_keeps_mail_account);
    RUN_TEST(test_session_parse_stalwart);
    RUN_TEST(test_session_redirect_wellknown);
    return UNITY_END();
}
