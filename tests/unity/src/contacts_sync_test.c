#include "harness.h"
#include "unity.h"

#include <string.h>


static void start_contacts_account(const char *id, char *path, size_t path_n) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    int n;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(session_url, sizeof(session_url), "%s/jmap/session?contacts=1", url);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(session_url));
    add_fixture_account(id, session_url, ca);
    db_path_for_cfg(path, path_n);
}

static void wait_contacts_idle(const char *id, const char *path, char *got, size_t got_n) {
    char sql[192];
    int n;

    n = snprintf(sql, sizeof(sql),
                 "SELECT count(*) FROM contact WHERE ra_id='%s/a1' AND id='c-ada' AND full_name='Ada Lovelace'", id);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
    n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM account_state WHERE account_id='%s' AND state='idle'", id);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
}


void test_contacts_initial(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *books;
    json_t *rows;
    json_t *item;

    start_contacts_account("init", path, sizeof(path));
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
    TEST_ASSERT_TRUE(json_is_string(json_object_get(json_array_get(rows, 0), "primaryEmail")));
    TEST_ASSERT_TRUE(json_array_size(json_object_get(json_array_get(rows, 0), "emails")) >= 1);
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


void test_addressbook_create_rename(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *books;
    int i;
    int found = 0;

    start_contacts_account("books", path, sizeof(path));
    wait_contacts_idle("books", path, got, sizeof(got));
    root = call_reply("addressbook.create", "{\"name\":\"Friends\",\"raId\":\"books/a1\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM addressbook WHERE ra_id='books/a1' AND name='Friends'", 1, "books", got, sizeof(got)),
        got);
    wait_queue_idle(path, "books", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM addressbook WHERE ra_id='books/a1' AND name='Friends'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM addressbook WHERE ra_id='books/a1' AND id LIKE 'c%'"));

    root = call_reply("addressbook.list", "{\"accountId\":\"books\"}");
    assert_ok(root);
    books = json_object_get(json_object_get(root, "data"), "books");
    for (i = 0; i < (int)json_array_size(books); i++) {
        json_t *book = json_array_get(books, i);

        if (strcmp(json_string_value(json_object_get(book, "name")), "Friends") == 0) {
            found = 1;
            TEST_ASSERT_TRUE(json_is_array(json_object_get(book, "marks")));
        }
    }
    TEST_ASSERT_EQUAL_INT(1, found);
    {
        const char *book_id = NULL;

        for (i = 0; i < (int)json_array_size(books); i++) {
            json_t *book = json_array_get(books, i);

            if (strcmp(json_string_value(json_object_get(book, "name")), "Friends") == 0) {
                book_id = json_string_value(json_object_get(book, "id"));
            }
        }
        TEST_ASSERT_NOT_NULL(book_id);
        {
            char args[192];
            int n = snprintf(args, sizeof(args), "{\"id\":\"%s\",\"name\":\"Pals\"}", book_id);

            TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
            json_decref(root);
            root = call_reply("addressbook.rename", args);
            assert_ok(root);
        }
    }
    json_decref(root);
    wait_queue_idle(path, "books", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM addressbook WHERE ra_id='books/a1' AND name='Pals'"));
}


void test_contacts_delta(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;
    int n;

    start_contacts_account("delta", path, sizeof(path));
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


void test_contact_save_preserves_unknown(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *card;
    json_t *name;

    start_contacts_account("saveu", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='saveu/a1' AND id='c-ada'", 1, "saveu", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='saveu' AND state='idle'", 1, "saveu", got, sizeof(got)),
        got);
    root = call_reply("contact.allow_remote", "{\"id\":\"saveu/a1/c-ada\",\"allow\":true}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("contact.get", "{\"id\":\"saveu/a1/c-ada\"}");
    assert_ok(root);
    card = json_deep_copy(json_object_get(json_object_get(root, "data"), "card"));
    json_decref(root);
    TEST_ASSERT_NOT_NULL(card);
    json_object_del(card, "x-pavillion-unknown");
    name = json_object();
    TEST_ASSERT_NOT_NULL(name);
    json_object_set_new(name, "full", json_string("Ada Byron"));
    json_object_set_new(card, "name", name);
    {
        json_t *args = json_object();
        char *text;

        json_object_set_new(args, "id", json_string("saveu/a1/c-ada"));
        json_object_set_new(args, "card", card);
        text = json_dumps(args, JSON_COMPACT);
        json_decref(args);
        TEST_ASSERT_NOT_NULL(text);
        root = call_reply("contact.save", text);
        free(text);
    }
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "saveu", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='saveu/a1' AND id='c-ada' AND full_name='Ada Byron'",
        1, "saveu", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT allow_remote FROM contact WHERE ra_id='saveu/a1' AND id='c-ada'"));
    root = call_reply("contact.get", "{\"id\":\"saveu/a1/c-ada\"}");
    assert_ok(root);
    card = json_object_get(json_object_get(root, "data"), "card");
    TEST_ASSERT_EQUAL_STRING("keep-me", json_string_value(json_object_get(card, "x-pavillion-unknown")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(json_object_get(root, "data"), "allowRemote")));
    json_decref(root);
}


void test_contact_save_conflict_reapplies(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char api[512];
    json_t *root;
    json_t *card;
    json_t *name;

    start_contacts_account("savec", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='savec/a1' AND id='c-ada'", 1, "savec", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='savec' AND state='idle'", 1, "savec", got, sizeof(got)),
        got);
    snprintf(api, sizeof(api), "%s/jmap/api", url);
    TEST_ASSERT_EQUAL_INT(0, fixture_jmap_ok(api, ca,
        "{\"using\":[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:contacts\"],"
        "\"methodCalls\":[[\"ContactCard/set\",{\"accountId\":\"a1\",\"update\":{\"c-ada\":"
        "{\"organizations\":{\"o1\":{\"name\":\"Difference Engine\"}}}}},\"c1\"]]}",
        "ContactCard/set"));
    root = call_reply("contact.get", "{\"id\":\"savec/a1/c-ada\"}");
    assert_ok(root);
    card = json_deep_copy(json_object_get(json_object_get(root, "data"), "card"));
    json_decref(root);
    TEST_ASSERT_NOT_NULL(card);
    name = json_object();
    TEST_ASSERT_NOT_NULL(name);
    json_object_set_new(name, "full", json_string("Ada Byron"));
    json_object_set_new(card, "name", name);
    {
        json_t *args = json_object();
        char *text;

        json_object_set_new(args, "id", json_string("savec/a1/c-ada"));
        json_object_set_new(args, "card", card);
        text = json_dumps(args, JSON_COMPACT);
        json_decref(args);
        TEST_ASSERT_NOT_NULL(text);
        root = call_reply("contact.save", text);
        free(text);
    }
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "savec", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM contact WHERE ra_id='savec/a1' AND id='c-ada' AND full_name='Ada Byron'"));
    TEST_ASSERT_TRUE(trace_count("ContactCard/set:stateMismatch") >= 1);
}


void test_card_unknown_fields_preserved(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *card;

    start_contacts_account("unk", path, sizeof(path));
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

void test_contact_move(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *books;
    json_t *contacts;
    char friends[256];
    int i;

    friends[0] = '\0';

    start_contacts_account("move", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='move/a1' AND id='c-ada'", 1, "move", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='move' AND state='idle'", 1, "move", got, sizeof(got)),
        got);
    root = call_reply("addressbook.create", "{\"name\":\"Friends\",\"raId\":\"move/a1\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM addressbook WHERE ra_id='move/a1' AND name='Friends'", 1, "move", got, sizeof(got)),
        got);
    wait_queue_idle(path, "move", got, sizeof(got));
    root = call_reply("addressbook.list", "{\"accountId\":\"move\"}");
    assert_ok(root);
    books = json_object_get(json_object_get(root, "data"), "books");
    for (i = 0; i < (int)json_array_size(books); i++) {
        json_t *book = json_array_get(books, i);

        if (strcmp(json_string_value(json_object_get(book, "name")), "Friends") == 0) {
            const char *id = json_string_value(json_object_get(book, "id"));

            TEST_ASSERT_NOT_NULL(id);
            TEST_ASSERT_TRUE(strlen(id) + 1 <= sizeof(friends));
            memcpy(friends, id, strlen(id) + 1);
        }
    }
    TEST_ASSERT_TRUE(friends[0] != '\0');
    json_decref(root);
    {
        json_t *args = json_object();
        char *text;

        json_object_set_new(args, "id", json_string("move/a1/c-ada"));
        json_object_set_new(args, "bookId", json_string(friends));
        text = json_dumps(args, JSON_COMPACT);
        json_decref(args);
        TEST_ASSERT_NOT_NULL(text);
        root = call_reply("contact.move", text);
        free(text);
    }
    assert_ok(root);
    json_decref(root);
    wait_queue_idle(path, "move", got, sizeof(got));
    root = call_reply("contact.list", "{\"offset\":0,\"limit\":20}");
    assert_ok(root);
    contacts = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_TRUE(json_array_size(contacts) >= 1);
    json_decref(root);
    wait_queue_idle(path, "move", got, sizeof(got));
    root = call_reply("contact.get", "{\"id\":\"move/a1/c-ada\"}");
    assert_ok(root);
    {
        json_t *card = json_object_get(json_object_get(root, "data"), "card");
        json_t *map = json_object_get(card, "addressBookIds");
        const char *book = friends + strlen("move/a1/");

        TEST_ASSERT_TRUE(strncmp(friends, "move/a1/", 8) == 0);

        TEST_ASSERT_TRUE(json_is_true(json_object_get(map, book)));
        TEST_ASSERT_EQUAL_INT(1, (int)json_object_size(map));
    }
    json_decref(root);
}

void test_contact_photo_blob(void) {
    char path[160];
    char got[192];
    PavBytes page;

    start_contacts_account("photo", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM contact WHERE ra_id='photo/a1' AND id='c-ada'", 1, "photo", got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='photo' AND state='idle'", 1, "photo", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("photo/a1", "photo1"));
    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
        "{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://localhost/photo%2Fa1/photo1\",\"method\":\"GET\"}",
        &page));
    TEST_ASSERT_EQUAL_INT(200, page.status);
    TEST_ASSERT_TRUE(page.body_len > 0);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);

    memset(&page, 0, sizeof(page));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(
        "{\"scheme\":\"pav-blob\",\"url\":\"pav-blob://localhost/photo%2Fa1/missing-photo\",\"method\":\"GET\"}",
        &page));
    TEST_ASSERT_EQUAL_INT(404, page.status);
    pavillion_free(page.headers_json);
    pavillion_free(page.body);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_contacts_initial);
    RUN_TEST(test_addressbook_create_rename);
    RUN_TEST(test_contacts_delta);
    RUN_TEST(test_card_unknown_fields_preserved);
    RUN_TEST(test_contact_save_preserves_unknown);
    RUN_TEST(test_contact_save_conflict_reapplies);
    RUN_TEST(test_contact_move);
    RUN_TEST(test_contact_photo_blob);
    return UNITY_END();
}
