#include "harness.h"
#include "unity.h"


void test_mailbox_list_tree_shape(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *nodes;
    json_t *account;
    json_t *inbox;
    json_t *later;
    json_t *sent;
    json_t *drafts;
    json_int_t inbox_order;
    json_int_t sent_order;
    json_int_t drafts_order;

    sync_slot("tree", 1, path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='tree' AND state='idle'", 1, "tree", got, sizeof(got)),
        got);

    root = call_reply("mailbox.list", "{\"accountId\":\"tree\"}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(7, json_array_size(nodes));
    account = node_by_id(nodes, "tree");
    inbox = node_by_id(nodes, "mbx:tree/a1:in");
    later = node_by_id(nodes, "mbx:tree/a1:later");
    sent = node_by_id(nodes, "mbx:tree/a1:sent");
    drafts = node_by_id(nodes, "mbx:tree/a1:drafts");
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_NOT_NULL(inbox);
    TEST_ASSERT_NOT_NULL(later);
    TEST_ASSERT_NOT_NULL(sent);
    TEST_ASSERT_NOT_NULL(drafts);

    TEST_ASSERT_EQUAL_STRING("account", json_string_value(json_object_get(account, "kind")));
    TEST_ASSERT_EQUAL_STRING("#336699", json_string_value(json_object_get(account, "swatch")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(account, "order")));
    TEST_ASSERT_EQUAL_STRING("Box", json_string_value(json_object_get(account, "label")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(account, "hasChildren")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(account, "unread")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(account, "total")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(account, "role")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(account, "parentId")));

    TEST_ASSERT_EQUAL_STRING("tree", json_string_value(json_object_get(inbox, "parentId")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(inbox, "hasChildren")));
    TEST_ASSERT_EQUAL_STRING("inbox", json_string_value(json_object_get(inbox, "role")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(inbox, "swatch")));
    TEST_ASSERT_EQUAL_STRING("mailbox", json_string_value(json_object_get(inbox, "kind")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(inbox, "subscribed")) ||
                     json_is_false(json_object_get(inbox, "subscribed")));
    TEST_ASSERT_NULL(json_object_get(account, "subscribed"));

    TEST_ASSERT_EQUAL_STRING("mbx:tree/a1:in", json_string_value(json_object_get(later, "parentId")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(later, "unread")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(later, "total")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(later, "role")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(later, "hasChildren")));
    TEST_ASSERT_EQUAL_STRING("Later", json_string_value(json_object_get(later, "label")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(sent, "hasChildren")));

    inbox_order = json_integer_value(json_object_get(inbox, "order"));
    sent_order = json_integer_value(json_object_get(sent, "order"));
    drafts_order = json_integer_value(json_object_get(drafts, "order"));
    TEST_ASSERT_TRUE(inbox_order < sent_order);
    TEST_ASSERT_TRUE(sent_order < drafts_order);
    json_decref(root);

    TEST_ASSERT_TRUE(exec_sql(path,
        "INSERT INTO email (ra_id, id, subject, from_json, received_at, seen, draft, keywords) VALUES "
        "('tree/a1', 'plain', 'Plain', '[]', 10, 0, 0, NULL),"
        "('tree/a1', 'draft', 'Draft', '[]', 20, 0, 1, NULL),"
        "('tree/a1', 'gone', 'Gone', '[]', 30, 0, 0, '{\"$deleted\":true}'),"
        "('tree/a1', 'both', 'Both', '[]', 40, 0, 0, NULL),"
        "('tree/a1', 'read', 'Read', '[]', 50, 1, 0, NULL);"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'later', 10 FROM email WHERE ra_id='tree/a1' AND id='plain';"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'later', 20 FROM email WHERE ra_id='tree/a1' AND id='draft';"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'later', 30 FROM email WHERE ra_id='tree/a1' AND id='gone';"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'later', 40 FROM email WHERE ra_id='tree/a1' AND id='both';"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'in', 40 FROM email WHERE ra_id='tree/a1' AND id='both';"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, 'tree/a1', 'later', 50 FROM email WHERE ra_id='tree/a1' AND id='read';") > 0);
    TEST_ASSERT_EQUAL_INT(3, scalar_int(path, "SELECT total FROM mailbox WHERE ra_id='tree/a1' AND id='later'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT unread FROM mailbox WHERE ra_id='tree/a1' AND id='later'"));

    root = call_reply("mailbox.list", "{\"accountId\":\"tree\"}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    account = node_by_id(nodes, "tree");
    inbox = node_by_id(nodes, "mbx:tree/a1:in");
    later = node_by_id(nodes, "mbx:tree/a1:later");
    TEST_ASSERT_NOT_NULL(account);
    TEST_ASSERT_NOT_NULL(inbox);
    TEST_ASSERT_NOT_NULL(later);
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(account, "unread")));
    TEST_ASSERT_EQUAL_INT(5, (int)json_integer_value(json_object_get(account, "total")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(inbox, "unread")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(inbox, "total")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(later, "unread")));
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(later, "total")));
    json_decref(root);

    root = call_reply("mailbox.list", "{\"accountId\":\"nope\"}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(0, json_array_size(nodes));
    json_decref(root);
    assert_bad_account_id("mailbox.list", "{\"accountId\":1}");
    assert_bad_account_id("mailbox.list", "{\"accountId\":\"\"}");

    root = call_reply("identity.list", "{\"accountId\":\"nope\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, json_array_size(json_object_get(json_object_get(root, "data"), "identities")));
    json_decref(root);
    assert_bad_account_id("identity.list", "{\"accountId\":1}");
    assert_bad_account_id("identity.list", "{\"accountId\":\"\"}");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_mailbox_list_tree_shape);
    return UNITY_END();
}
