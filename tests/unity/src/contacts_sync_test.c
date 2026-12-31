#include "harness.h"
#include "unity.h"


static void wait_contacts_idle(const char *id, const char *path, char *got, size_t got_n) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='init/a1' AND id='c-ada' AND full_name='Ada Lovelace'",
        1, id, got, got_n), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='init' AND state='idle'", 1, id, got, got_n),
        got);
}


void test_contacts_initial(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *books;
    json_t *rows;
    json_t *item;

    sync_slot("init", 0, path, sizeof(path));
    wait_contacts_idle("init", path, got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM addressbook WHERE ra_id='init/a1' AND id='ab1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM addressbook WHERE ra_id='init/a2' AND id='ab2'"));
    TEST_ASSERT_EQUAL_INT(2, scalar_int(path, "SELECT count(*) FROM contact WHERE ra_id='init/a1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact WHERE ra_id='init/a2' AND id='c-alice'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a1' AND type='AddressBook' AND state='ab-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a1' AND type='ContactCard' AND state='card-1'"));
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("init/a1", "photo1"));

    root = call_reply("addressbook.list", "{\"accountId\":\"init\"}");
    assert_ok(root);
    books = json_object_get(json_object_get(root, "data"), "books");
    TEST_ASSERT_EQUAL_INT(2, json_array_size(books));
    TEST_ASSERT_EQUAL_STRING("init/a1/ab1", json_string_value(json_object_get(json_array_get(books, 0), "id")));
    json_decref(root);

    root = call_reply("contact.list", "{\"smartId\":\"cs:all\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(3, json_array_size(rows));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("contact.list", "{\"letter\":\"L\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, json_array_size(rows));
    TEST_ASSERT_EQUAL_STRING("Ada Lovelace", json_string_value(json_object_get(json_array_get(rows, 0), "fullName")));
    json_decref(root);

    root = call_reply("contact.list", "{\"query\":\"Turing\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, json_array_size(rows));
    item = json_array_get(rows, 0);
    TEST_ASSERT_EQUAL_STRING("init/a1/c-alan", json_string_value(json_object_get(item, "id")));
    json_decref(root);

    root = call_reply("contact.list", "{\"bookId\":\"init/a2/ab2\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, json_array_size(rows));
    json_decref(root);
}


void test_contacts_delta(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;
    int n;

    sync_slot("delta", 0, path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='delta/a1' AND id='c-ada' AND full_name='Ada Lovelace'",
        1, "delta", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='delta' AND state='idle'", 1, "delta", got, sizeof(got)),
        got);
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    TEST_ASSERT_EQUAL_INT(0, fixture_jmap_ok(api, ca,
        "{\"using\":[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:contacts\"],"
        "\"methodCalls\":[[\"ContactCard/set\",{\"accountId\":\"a1\",\"update\":{\"c-ada\":"
        "{\"name\":{\"full\":\"Ada Byron\",\"components\":[{\"kind\":\"given\",\"value\":\"Ada\"},"
        "{\"kind\":\"surname\",\"value\":\"Byron\"}]}}}},\"c1\"]]}",
        "ContactCard/set"));
    n = pav_sync_attempt_count("delta");
    root = call_reply("sync.now", "{\"accountId\":\"delta\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("delta", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='delta/a1' AND id='c-ada' AND full_name='Ada Byron'",
        1, "delta", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='delta' AND state='idle'", 1, "delta", got, sizeof(got)),
        got);
}


void test_card_unknown_fields_preserved(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *card;

    sync_slot("unk", 0, path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='unk/a1' AND id='c-ada'", 1, "unk", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='unk' AND state='idle'", 1, "unk", got, sizeof(got)),
        got);
    root = call_reply("contact.get", "{\"id\":\"unk/a1/c-ada\"}");
    assert_ok(root);
    card = json_object_get(json_object_get(root, "data"), "card");
    TEST_ASSERT_EQUAL_STRING("keep-me", json_string_value(json_object_get(card, "x-pavillion-unknown")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(json_object_get(root, "data"), "allowRemote")));
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_contacts_initial);
    RUN_TEST(test_contacts_delta);
    RUN_TEST(test_card_unknown_fields_preserved);
    return UNITY_END();
}
