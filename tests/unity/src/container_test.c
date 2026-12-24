#include "harness.h"
#include "unity.h"


/* A kind registered after start still flushes. */
void test_op_kind_registered_later_flushes(void) {
    char path[160];
    char got[192];
    json_t *payload;
    int64_t op_id = 0;

    start_queue_account("qlat", path, sizeof(path), got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(0, pav_op_register("test.later", later_apply, later_build, later_result));
    payload = json_object();
    TEST_ASSERT_NOT_NULL(payload);
    json_object_set_new(payload, "id", json_string("e0"));
    TEST_ASSERT_EQUAL_INT(0, pav_op_enqueue("qlat/a1", "test.later", payload, 0, &op_id));
    json_decref(payload);
    TEST_ASSERT_TRUE(op_id > 0);
    wait_queue_idle(path, "qlat", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM op_queue WHERE kind='test.later' AND status='done'"));
    TEST_ASSERT_TRUE(trace_count("Email/set") >= 1);
    remove_fixture_account("qlat");
}


/* 20 ops, reconnect, and a conflicting client change. make test leaves
   PAV_QUEUE_CONTAINER unset and returns here. */
void test_queue_container(void) {
    const char *gate = getenv("PAV_QUEUE_CONTAINER");
    char ca[512];
    char cwd[384];
    char path[160];
    char got[192];
    char body[1024];
    char dir[512];
    char ra[160];
    char later[128];
    char trash[128];
    char ids[20][128];
    char args[512];
    char sql[512];
    json_t *root;
    int i;
    int n;
    int flagged;
    int moved;
    int deleted;
    char *import_script =
        "#!/bin/bash\n"
        "set -euo pipefail\n"
        "base=https://localhost:1443\n"
        "user=${PAV_GATE_USER}\n"
        "pass=${PAV_GATE_PASS}\n"
        "ca=${PAV_GATE_CA}\n"
        "aid=${PAV_GATE_AID}\n"
        "box=${PAV_GATE_INBOX}\n"
        "tmp=$(mktemp)\n"
        "body=$(mktemp)\n"
        "cleanup() { rm -f \"$tmp\" \"$body\"; }\n"
        "trap cleanup EXIT\n"
        "sess=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail --max-time 20 --cacert \"$ca\" "
        "--config - -L \"$base/.well-known/jmap\")\n"
        "upload=$(jq -r --arg id \"$aid\" '.uploadUrl // empty | split(\"{accountId}\") | join($id)' <<<\"$sess\")\n"
        "[ -n \"$upload\" ]\n"
        "for i in $(seq 1 10); do\n"
        "  printf 'From: Gate <gate@pavillion.test>\\r\\nTo: andrew@test-a.local\\r\\n"
        "Subject: Pavillion m6 gate %s\\r\\nMessage-ID: <m6-gate-%s@pavillion.test>\\r\\n"
        "Date: Tue, 14 Nov 2023 22:13:21 +0000\\r\\nMIME-Version: 1.0\\r\\n"
        "Content-Type: text/plain; charset=utf-8\\r\\n\\r\\nm6 gate\\n' \"$i\" \"$i\" > \"$tmp\"\n"
        "  blob=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: message/rfc822' --data-binary \"@$tmp\" \"$upload\")\n"
        "  bid=$(jq -r '.blobId // empty' <<<\"$blob\")\n"
        "  [ -n \"$bid\" ]\n"
        "  jq -nc --arg id \"$aid\" --arg b \"$bid\" --arg box \"$box\" --arg cid \"c$i\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Email/import\",{accountId:$id,emails:{($cid):{blobId:$b,mailboxIds:{($box):true},"
        "keywords:{\"$seen\":true},receivedAt:\"2023-11-14T22:13:21Z\"}}},\"i\"]]}' > \"$body\"\n"
        "  imp=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "  jq -e '.methodResponses[0][1].created | length == 1' <<<\"$imp\" >/dev/null\n"
        "done\n";
    char *check_script =
        "#!/bin/bash\n"
        "set -euo pipefail\n"
        "base=https://localhost:1443\n"
        "user=${PAV_GATE_USER}\n"
        "pass=${PAV_GATE_PASS}\n"
        "ca=${PAV_GATE_CA}\n"
        "aid=${PAV_GATE_AID}\n"
        "later=${PAV_GATE_LATER}\n"
        "trash=${PAV_GATE_TRASH}\n"
        "body=$(mktemp)\n"
        "cleanup() { rm -f \"$body\"; }\n"
        "trap cleanup EXIT\n"
        "ids=$(jq -Rsc 'split(\"\\n\") | map(select(length>0))' /tmp/pav-m6-ids)\n"
        "jq -nc --arg id \"$aid\" --argjson ids \"$ids\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Email/get\",{accountId:$id,ids:$ids,properties:[\"id\",\"keywords\",\"mailboxIds\"]},\"g\"]]}' > \"$body\"\n"
        "got=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "jq -e --arg later \"$later\" --arg trash \"$trash\" --argjson ids \"$ids\" '\n"
        "  .methodResponses[0][1].list as $list\n"
        "  | ($list | length) == 20\n"
        "  | ($ids[0:10] | all(. as $id | ($list[] | select(.id == $id) | .keywords[\"$flagged\"] == true)))\n"
        "  | ($ids[10:15] | all(. as $id | ($list[] | select(.id == $id) | .mailboxIds[$later] == true)))\n"
        "  | ($ids[15:20] | all(. as $id | ($list[] | select(.id == $id) | .mailboxIds[$trash] == true)))\n"
        "' <<<\"$got\" >/dev/null\n";
    char *conflict_script =
        "#!/bin/bash\n"
        "set -euo pipefail\n"
        "base=https://localhost:1443\n"
        "user=${PAV_GATE_USER}\n"
        "pass=${PAV_GATE_PASS}\n"
        "ca=${PAV_GATE_CA}\n"
        "aid=${PAV_GATE_AID}\n"
        "eid=${PAV_GATE_EMAIL}\n"
        "body=$(mktemp)\n"
        "cleanup() { rm -f \"$body\"; }\n"
        "trap cleanup EXIT\n"
        "jq -nc --arg id \"$aid\" --arg eid \"$eid\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Email/set\",{accountId:$id,update:{($eid):{\"keywords/$answered\":true}}},\"s\"]]}' > \"$body\"\n"
        "set=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "jq -e '.methodResponses[0][0] == \"Email/set\" and ((.methodResponses[0][1].notUpdated // {}) | length) == 0' "
        "<<<\"$set\" >/dev/null\n";

    if (gate == NULL || strcmp(gate, "1") != 0) {
        return;
    }
    TEST_ASSERT_NOT_NULL(getcwd(cwd, sizeof(cwd)));
    n = snprintf(ca, sizeof(ca), "%s/build/stalwart-tls/test-ca.crt", cwd);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(ca));
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(dir, sizeof(dir), "%s", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"https://localhost:1443/.well-known/jmap\","
                 "\"username\":\"andrew@test-a.local\",\"secret\":\"pavtest-pw\","
                 "\"id\":\"m6gate\",\"name\":\"Gate\",\"caFile\":\"%s\",\"fetchBodies\":\"none\"}",
                 ca);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m6gate' AND state='idle'", 1, "m6gate", got,
        sizeof(got)),
        got);
    scalar_text(path, "SELECT id FROM remote_account WHERE account_id='m6gate' AND is_personal=1", ra, sizeof(ra));
    TEST_ASSERT_TRUE(ra[0] != '\0');
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_USER", "andrew@test-a.local", 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_PASS", "pavtest-pw", 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_CA", ca, 1));
    scalar_text(path, "SELECT jmap_account_id FROM remote_account WHERE id=(SELECT id FROM remote_account WHERE account_id='m6gate' AND is_personal=1)",
                body, sizeof(body));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_AID", body, 1));
    n = snprintf(sql, sizeof(sql), "SELECT id FROM mailbox WHERE ra_id='%s' AND role='inbox'", ra);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    scalar_text(path, sql, body, sizeof(body));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_INBOX", body, 1));
    write_text("/tmp/pav-m6-gate.sh", import_script);
    run_gate_script("/tmp/pav-m6-gate.sh", "/tmp/pav-m6-gate.out", "/tmp/pav-m6-gate.err");
    root = call_reply("sync.now", "{\"accountId\":\"m6gate\"}");
    assert_ok(root);
    json_decref(root);
    n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s'", ra);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count_tries(path, sql, 20, "m6gate", got, sizeof(got), 1200), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m6gate' AND state='idle'", 1, "m6gate", got,
        sizeof(got)),
        got);
    n = snprintf(sql, sizeof(sql), "SELECT id FROM mailbox WHERE ra_id='%s' AND name='Later'", ra);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    scalar_text(path, sql, later, sizeof(later));
    n = snprintf(sql, sizeof(sql), "SELECT id FROM mailbox WHERE ra_id='%s' AND role='trash'", ra);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    scalar_text(path, sql, trash, sizeof(trash));
    TEST_ASSERT_TRUE(later[0] != '\0' && trash[0] != '\0');
    {
        FILE *idf = fopen("/tmp/pav-m6-ids", "wb");

        TEST_ASSERT_NOT_NULL(idf);
        for (i = 0; i < 20; i++) {
            n = snprintf(sql, sizeof(sql),
                         "SELECT id FROM email WHERE ra_id='%s' ORDER BY rowid LIMIT 1 OFFSET %d", ra, i);
            TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
            scalar_text(path, sql, ids[i], sizeof(ids[i]));
            TEST_ASSERT_TRUE(ids[i][0] != '\0');
            TEST_ASSERT_TRUE(fprintf(idf, "%s\n", ids[i]) > 0);
        }
        TEST_ASSERT_EQUAL_INT(0, fclose(idf));
    }
    for (i = 0; i < 10; i++) {
        n = snprintf(args, sizeof(args), "{\"ids\":[\"%s\"],\"raId\":\"%s\",\"flagged\":true}", ids[i], ra);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
        root = call_reply("message.set_flags", args);
        assert_ok(root);
        json_decref(root);
    }
    for (i = 10; i < 15; i++) {
        n = snprintf(args, sizeof(args), "{\"ids\":[\"%s\"],\"raId\":\"%s\",\"mailboxId\":\"%s\"}", ids[i], ra, later);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
        root = call_reply("message.move", args);
        assert_ok(root);
        json_decref(root);
    }
    for (i = 15; i < 20; i++) {
        n = snprintf(args, sizeof(args), "{\"ids\":[\"%s\"],\"raId\":\"%s\"}", ids[i], ra);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
        root = call_reply("message.delete", args);
        assert_ok(root);
        json_decref(root);
    }
    wait_queue_idle(path, "m6gate", got, sizeof(got));
    for (i = 0; i < 10; i++) {
        n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s' AND id='%s' AND flagged=1", ra,
                     ids[i]);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
        TEST_ASSERT_EQUAL_INT(1, scalar_int(path, sql));
    }
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_LATER", later, 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_TRASH", trash, 1));
    write_text("/tmp/pav-m6-gate.sh", check_script);
    run_gate_script("/tmp/pav-m6-gate.sh", "/tmp/pav-m6-gate.out", "/tmp/pav-m6-gate.err");
    pavillion_stop();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    root = call_reply("sync.now", "{\"accountId\":\"m6gate\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m6gate' AND state='idle'", 1, "m6gate", got,
        sizeof(got)),
        got);
    flagged = 0;
    moved = 0;
    deleted = 0;
    for (i = 0; i < 10; i++) {
        n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s' AND id='%s' AND flagged=1", ra,
                     ids[i]);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
        flagged += scalar_int(path, sql);
    }
    for (i = 10; i < 15; i++) {
        n = snprintf(sql, sizeof(sql),
                     "SELECT count(*) FROM email_mailbox WHERE ra_id='%s' AND mailbox_id='%s' "
                     "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='%s' AND id='%s')",
                     ra, later, ra, ids[i]);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
        moved += scalar_int(path, sql);
    }
    for (i = 15; i < 20; i++) {
        n = snprintf(sql, sizeof(sql),
                     "SELECT count(*) FROM email_mailbox WHERE ra_id='%s' AND mailbox_id='%s' "
                     "AND email_rowid=(SELECT rowid FROM email WHERE ra_id='%s' AND id='%s')",
                     ra, trash, ra, ids[i]);
        TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
        deleted += scalar_int(path, sql);
    }
    TEST_ASSERT_EQUAL_INT(10, flagged);
    TEST_ASSERT_EQUAL_INT(5, moved);
    TEST_ASSERT_EQUAL_INT(5, deleted);
    write_text("/tmp/pav-m6-gate.sh", check_script);
    run_gate_script("/tmp/pav-m6-gate.sh", "/tmp/pav-m6-gate.out", "/tmp/pav-m6-gate.err");
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_EMAIL", ids[0], 1));
    write_text("/tmp/pav-m6-gate.sh", conflict_script);
    run_gate_script("/tmp/pav-m6-gate.sh", "/tmp/pav-m6-gate.out", "/tmp/pav-m6-gate.err");
    root = call_reply("sync.now", "{\"accountId\":\"m6gate\"}");
    assert_ok(root);
    json_decref(root);
    n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s' AND id='%s' AND answered=1 AND flagged=1",
                 ra, ids[0]);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "m6gate", got, sizeof(got)), got);
    root = call_reply("account.remove", "{\"id\":\"m6gate\"}");
    assert_ok(root);
    json_decref(root);
    unsetenv("PAV_GATE_PASS");
    remove("/tmp/pav-m6-gate.sh");
    remove("/tmp/pav-m6-gate.out");
    remove("/tmp/pav-m6-gate.err");
    remove("/tmp/pav-m6-ids");
}


/* One real poll, not sync.now. make test leaves PAV_DELTA_CONTAINER unset and returns here. */
void test_delta_container(void) {
    const char *gate = getenv("PAV_DELTA_CONTAINER");
    char ca[512];
    char cwd[384];
    char path[160];
    char got[192];
    char body[1024];
    char aid[128];
    char email_id[128];
    char inbox[128];
    char line[256];
    char sql[512];
    char *script =
        "#!/bin/bash\n"
        "set -euo pipefail\n"
        "base=https://localhost:1443\n"
        "user=${PAV_GATE_USER}\n"
        "pass=${PAV_GATE_PASS}\n"
        "ca=${PAV_GATE_CA}\n"
        "aid=${PAV_GATE_AID}\n"
        "old=${PAV_GATE_EMAIL}\n"
        "box=${PAV_GATE_INBOX}\n"
        "tmp=$(mktemp)\n"
        "body=$(mktemp)\n"
        "cleanup() { rm -f \"$tmp\" \"$body\"; }\n"
        "trap cleanup EXIT\n"
        "printf 'From: Gate <gate@pavillion.test>\\r\\nTo: andrew@test-a.local\\r\\n"
        "Subject: Pavillion m5 gate\\r\\nMessage-ID: <m5-gate@pavillion.test>\\r\\n"
        "Date: Tue, 14 Nov 2023 22:13:21 +0000\\r\\nMIME-Version: 1.0\\r\\n"
        "Content-Type: text/plain; charset=utf-8\\r\\n\\r\\nflag and delete\\n' > \"$tmp\"\n"
        "sess=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail --max-time 20 --cacert \"$ca\" "
        "--config - -L \"$base/.well-known/jmap\")\n"
        "upload=$(jq -r --arg id \"$aid\" '.uploadUrl // empty | split(\"{accountId}\") | join($id)' <<<\"$sess\")\n"
        "[ -n \"$upload\" ]\n"
        "blob=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: message/rfc822' --data-binary \"@$tmp\" \"$upload\")\n"
        "bid=$(jq -r '.blobId // empty' <<<\"$blob\")\n"
        "[ -n \"$bid\" ]\n"
        "jq -nc --arg id \"$aid\" --arg b \"$bid\" --arg box \"$box\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Email/import\",{accountId:$id,emails:{c1:{blobId:$b,mailboxIds:{($box):true},"
        "keywords:{\"$seen\":true},receivedAt:\"2023-11-14T22:13:21Z\"}}},\"i\"]]}' > \"$body\"\n"
        "imp=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "newid=$(jq -r '.methodResponses[0][1].created.c1.id // empty' <<<\"$imp\")\n"
        "[ -n \"$newid\" ]\n"
        "jq -nc --arg id \"$aid\" --arg old \"$old\" --arg neu \"$newid\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Email/set\",{accountId:$id,update:{($old):{keywords:{\"$seen\":true,\"$flagged\":true}}},"
        "destroy:[$neu]},\"s\"]]}' > \"$body\"\n"
        "set=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "jq -e '.methodResponses[0][0] == \"Email/set\" and ((.methodResponses[0][1].notUpdated // {}) | length) == 0 "
        "and ((.methodResponses[0][1].notDestroyed // {}) | length) == 0' <<<\"$set\" >/dev/null\n"
        "jq -nc --arg id \"$aid\" --arg box \"$box\" "
        "'{using:[\"urn:ietf:params:jmap:core\",\"urn:ietf:params:jmap:mail\"],"
        "methodCalls:[[\"Mailbox/get\",{accountId:$id,ids:[$box]},\"m\"]]}' > \"$body\"\n"
        "mb=$(printf 'user = \"%s:%s\"\\n' \"$user\" \"$pass\" | curl -sS --fail-with-body --max-time 30 "
        "--cacert \"$ca\" --config - -H 'Content-Type: application/json' --data-binary \"@$body\" \"$base/jmap/\")\n"
        "total=$(jq -r '.methodResponses[0][1].list[0].totalEmails // empty' <<<\"$mb\")\n"
        "unread=$(jq -r '.methodResponses[0][1].list[0].unreadEmails // empty' <<<\"$mb\")\n"
        "[ -n \"$total\" ] && [ -n \"$unread\" ]\n"
        "printf 'total=%s\\nunread=%s\\n' \"$total\" \"$unread\"\n";
    FILE *out;
    json_t *root;
    int before;
    int total = -1;
    int unread = -1;
    int n;

    if (gate == NULL || strcmp(gate, "1") != 0) {
        return;
    }
    /* account.add rejects a relative caFile. */
    TEST_ASSERT_NOT_NULL(getcwd(cwd, sizeof(cwd)));
    n = snprintf(ca, sizeof(ca), "%s/build/stalwart-tls/test-ca.crt", cwd);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(ca));
    out = fopen(ca, "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(out, ca);
    fclose(out);
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"https://localhost:1443/.well-known/jmap\","
                 "\"username\":\"andrew@test-a.local\",\"secret\":\"pavtest-pw\","
                 "\"id\":\"m5gate\",\"name\":\"Gate\",\"caFile\":\"%s\"}",
                 ca);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m5gate' AND state='idle'", 1, "m5gate", got,
        sizeof(got)),
        got);
    before = scalar_int(path,
        "SELECT count(*) FROM email e JOIN remote_account r ON r.id=e.ra_id WHERE r.account_id='m5gate'");
    TEST_ASSERT_TRUE(before >= 1);
    scalar_text(path,
        "SELECT jmap_account_id FROM remote_account WHERE account_id='m5gate' AND is_personal=1", aid, sizeof(aid));
    scalar_text(path,
        "SELECT e.id FROM email e JOIN remote_account r ON r.id=e.ra_id WHERE r.account_id='m5gate' "
        "ORDER BY e.rowid LIMIT 1",
        email_id, sizeof(email_id));
    scalar_text(path,
        "SELECT m.id FROM mailbox m JOIN remote_account r ON r.id=m.ra_id "
        "WHERE r.account_id='m5gate' AND m.role='inbox'",
        inbox, sizeof(inbox));
    TEST_ASSERT_TRUE(aid[0] != '\0' && email_id[0] != '\0' && inbox[0] != '\0');
    write_text("/tmp/pav-m5-gate.sh", script);
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_USER", "andrew@test-a.local", 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_PASS", "pavtest-pw", 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_CA", ca, 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_AID", aid, 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_EMAIL", email_id, 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_INBOX", inbox, 1));
    n = system("bash /tmp/pav-m5-gate.sh > /tmp/pav-m5-gate.out 2>/tmp/pav-m5-gate.err");
    unsetenv("PAV_GATE_PASS");
    if (n != 0) {
        char err[512];
        FILE *ef = fopen("/tmp/pav-m5-gate.err", "rb");

        err[0] = '\0';
        if (ef != NULL) {
            size_t got_n = fread(err, 1, sizeof(err) - 1, ef);

            err[got_n] = '\0';
            fclose(ef);
        }
        TEST_FAIL_MESSAGE(err[0] != '\0' ? err : "container Email/set failed");
    }
    out = fopen("/tmp/pav-m5-gate.out", "rb");
    TEST_ASSERT_NOT_NULL(out);
    while (fgets(line, sizeof(line), out) != NULL) {
        if (sscanf(line, "total=%d", &total) == 1) {
            continue;
        }
        sscanf(line, "unread=%d", &unread);
    }
    fclose(out);
    TEST_ASSERT_TRUE(total >= 0 && unread >= 0);
    n = snprintf(sql, sizeof(sql),
                 "SELECT count(*) FROM email e JOIN remote_account r ON r.id=e.ra_id "
                 "WHERE r.account_id='m5gate' AND e.id='%s' AND e.flagged=1 AND e.seen=1",
                 email_id);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count_tries(path, sql, 1, "m5gate", got, sizeof(got), 3200), got);
    TEST_ASSERT_EQUAL_INT(before, scalar_int(path,
        "SELECT count(*) FROM email e JOIN remote_account r ON r.id=e.ra_id WHERE r.account_id='m5gate'"));
    n = snprintf(sql, sizeof(sql),
                 "SELECT count(*) FROM mailbox m JOIN remote_account r ON r.id=m.ra_id "
                 "JOIN account_state a ON a.account_id='m5gate' "
                 "WHERE r.account_id='m5gate' AND m.role='inbox' AND m.total=%d AND m.unread=%d AND a.state='idle'",
                 total, unread);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, "m5gate", got, sizeof(got)), got);
    root = call_reply("account.remove", "{\"id\":\"m5gate\"}");
    assert_ok(root);
    json_decref(root);
    remove("/tmp/pav-m5-gate.sh");
    remove("/tmp/pav-m5-gate.out");
    remove("/tmp/pav-m5-gate.err");
}


/* SMTP delivery against the container. make test leaves PAV_PUSH_CONTAINER unset. */
void test_push_container(void) {
    const char *gate = getenv("PAV_PUSH_CONTAINER");
    char ca[512];
    char cwd[384];
    char path[160];
    char got[192];
    char body[1024];
    char sql[512];
    char ra[128];
    char subj[80];
    char *script =
        "#!/bin/bash\n"
        "set -euo pipefail\n"
        "ca=${PAV_GATE_CA}\n"
        "tmp=$(mktemp)\n"
        "cleanup() { rm -f \"$tmp\"; }\n"
        "trap cleanup EXIT\n"
        "subj=${PAV_GATE_SUBJ}\n"
        "printf 'From: Andrew <andrew@test-a.local>\\r\\nTo: andrew@test-a.local\\r\\n"
        "Subject: Pavillion %s\\r\\nMessage-ID: <%s@pavillion.test>\\r\\n"
        "Date: Wed, 23 Dec 2026 18:00:00 +0000\\r\\nMIME-Version: 1.0\\r\\n"
        "Content-Type: text/plain; charset=utf-8\\r\\n\\r\\npush delivery\\n' \"$subj\" \"$subj\" > \"$tmp\"\n"
        "curl -sS --fail --max-time 20 --cacert \"$ca\" --url smtps://localhost:1465 "
        "--mail-from andrew@test-a.local --mail-rcpt andrew@test-a.local "
        "--user 'andrew@test-a.local:pavtest-pw' -T \"$tmp\"\n";
    json_t *root;
    int hits;
    int n;
    int64_t start;
    int64_t elapsed;

    if (gate == NULL || strcmp(gate, "1") != 0) {
        return;
    }
    TEST_ASSERT_NOT_NULL(getcwd(cwd, sizeof(cwd)));
    n = snprintf(ca, sizeof(ca), "%s/build/stalwart-tls/test-ca.crt", cwd);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(ca));
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"https://localhost:1443/.well-known/jmap\","
                 "\"username\":\"andrew@test-a.local\",\"secret\":\"pavtest-pw\","
                 "\"id\":\"m7gate\",\"name\":\"Gate\",\"caFile\":\"%s\",\"fetchBodies\":\"none\"}",
                 ca);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
    db_path_for_cfg(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m7gate' AND state='idle'", 1, "m7gate", got,
        sizeof(got)),
        got);
    wait_push_live("m7gate");
    scalar_text(path, "SELECT id FROM remote_account WHERE account_id='m7gate' AND is_personal=1", ra, sizeof(ra));
    TEST_ASSERT_TRUE(ra[0] != '\0');
    n = snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s'", ra);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_TRUE(scalar_int(path, sql) >= 1);
    msg_watch_begin("m7gate");
    n = snprintf(subj, sizeof(subj), "m7-gate-%lld", (long long)pav_now_ms());
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(subj));
    write_text("/tmp/pav-m7-gate.sh", script);
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_CA", ca, 1));
    TEST_ASSERT_EQUAL_INT(0, setenv("PAV_GATE_SUBJ", subj, 1));
    start = pav_now_ms();
    run_gate_script("/tmp/pav-m7-gate.sh", "/tmp/pav-m7-gate.out", "/tmp/pav-m7-gate.err");
    n = snprintf(sql, sizeof(sql),
                 "SELECT count(*) FROM email WHERE ra_id='%s' AND subject='Pavillion %s'", ra, subj);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count_tries(path, sql, 1, "m7gate", got, sizeof(got), 100), got);
    elapsed = pav_now_ms() - start;
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='m7gate' AND state='idle'", 1, "m7gate", got,
        sizeof(got)),
        got);
    hits = msg_watch_end();
    TEST_ASSERT_TRUE(hits >= 1);
    TEST_ASSERT_TRUE_MESSAGE(elapsed < 5000, "container delivery took 5 s or more");
    root = call_reply("account.remove", "{\"id\":\"m7gate\"}");
    assert_ok(root);
    json_decref(root);
    unsetenv("PAV_GATE_SUBJ");
    remove("/tmp/pav-m7-gate.sh");
    remove("/tmp/pav-m7-gate.out");
    remove("/tmp/pav-m7-gate.err");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_op_kind_registered_later_flushes);
    RUN_TEST(test_queue_container);
    RUN_TEST(test_delta_container);
    RUN_TEST(test_push_container);
    return UNITY_END();
}
