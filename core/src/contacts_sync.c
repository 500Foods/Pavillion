/* S-1. AddressBook and ContactCard on the M engine. Included from sync.c
   after the mail walk helpers, so this file can call begin_remote and the
   store writer. Contacts run after each remote's mail walk. */

#define PAV_CONTACTS_URN "urn:ietf:params:jmap:contacts"
#define PAV_SYNC_CONTACTS_MAX (1024u * 1024u)
#define PAV_SYNC_PHOTO_MAX (2u * 1024u * 1024u)
#define CONTACT_PHASE_HEAD 0
#define CONTACT_PHASE_GET 1
#define CONTACT_PHASE_PHOTO 2
#define CONTACT_RECENT_MS (30LL * 86400LL * 1000LL)

typedef struct BookRow {
    char id[128];
    char name[256];
    int is_default;
    char *my_rights;
} BookRow;

typedef struct CardRow {
    char id[128];
    char *card_json;
} CardRow;

typedef struct ContactResult {
    int kind;
    char account_id[64];
    uint64_t generation;
    char ra_id[256];
    char detail[160];
    int status;
    int auth_rc;
    int method_error;
    int ab_resync;
    int card_resync;
    int ab_more;
    int card_more;
    int query_total;
    int photo;
    char ab_state[128];
    char card_state[128];
    char photo_blob[128];
    BookRow *books;
    int book_n;
    int books_full;
    CardRow *cards;
    int card_n;
    SyncId *query_ids;
    int query_n;
    SyncId *ab_fetch;
    int ab_fetch_n;
    SyncId *card_fetch;
    int card_fetch_n;
    SyncId *ab_destroyed;
    int ab_destroyed_n;
    SyncId *card_destroyed;
    int card_destroyed_n;
    unsigned char *photo_bytes;
    size_t photo_len;
} ContactResult;

struct ContactWalk {
    int initial;
    int phase;
    int card_pos;
    int card_total;
    int pages;
    int changed;
    int ab_resyncs;
    int card_resyncs;
    int seen_lost;
    char ab_state[128];
    char card_state[128];
    SyncId *seen;
    int seen_n;
    SyncId *fetch;
    int fetch_n;
    SyncId *photos;
    int photo_n;
    int photo_i;
    SyncId *ab_fetch;
    int ab_fetch_n;
};

static void begin_contacts(PavSup *s, SupRemote *remote);
static void contacts_on_done(SyncReq *owned, int stopped);
static void apply_contacts(PavSup *s, void *result);
static void contacts_result_ids(const void *result, const char **account_id, uint64_t *generation);
static void free_contacts_result(void *result);
static void clear_contact_walk(SupRemote *remote);

static void clear_contact_walk(SupRemote *remote) {
    ContactWalk *w;

    if (remote == NULL) {
        return;
    }
    w = remote->contacts;
    if (w == NULL) {
        return;
    }
    free(w->seen);
    free(w->fetch);
    free(w->photos);
    free(w->ab_fetch);
    free(w);
    remote->contacts = NULL;
}

static void free_contacts_result(void *result) {
    ContactResult *r = result;
    int i;

    if (r == NULL) {
        return;
    }
    for (i = 0; i < r->book_n; i++) {
        free(r->books[i].my_rights);
    }
    for (i = 0; i < r->card_n; i++) {
        free(r->cards[i].card_json);
    }
    free(r->books);
    free(r->cards);
    free(r->query_ids);
    free(r->ab_fetch);
    free(r->card_fetch);
    free(r->ab_destroyed);
    free(r->card_destroyed);
    free(r->photo_bytes);
    free(r);
}

static int account_wants_contacts(const char *account_id) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    size_t i;

    if (load == NULL || load->profile == NULL || account_id == NULL) {
        return 1;
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (!json_is_array(accounts)) {
        return 1;
    }
    for (i = 0; i < json_array_size(accounts); i++) {
        json_t *acct = json_array_get(accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));
        json_t *flag;

        if (id == NULL || strcmp(id, account_id) != 0) {
            continue;
        }
        flag = json_object_get(acct, "syncContacts");
        return json_is_false(flag) ? 0 : 1;
    }
    return 1;
}

static void load_contact_states(const char *ra_id, char *ab, size_t ab_n, char *card, size_t card_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int rc;

    ab[0] = '\0';
    card[0] = '\0';
    if (pav_db_read_begin(&read) != 0) {
        return;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read), "SELECT type, state FROM sync_state WHERE ra_id = ?", -1, &stmt,
                           NULL) != SQLITE_OK) {
        pav_db_read_end(read);
        return;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *type = (const char *)sqlite3_column_text(stmt, 0);
        const char *state = (const char *)sqlite3_column_text(stmt, 1);

        if (type == NULL || state == NULL) {
            continue;
        }
        if (strcmp(type, "AddressBook") == 0) {
            copy_fit(ab, ab_n, state);
        } else if (strcmp(type, "ContactCard") == 0) {
            copy_fit(card, card_n, state);
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    (void)rc;
}

static int contact_note_id(SyncId **ids, int *n, const char *id) {
    SyncId *next;

    if (id == NULL || id[0] == '\0' || strlen(id) >= sizeof((*ids)[0].id)) {
        return -1;
    }
    next = realloc(*ids, (size_t)(*n + 1) * sizeof(**ids));
    if (next == NULL) {
        return -1;
    }
    *ids = next;
    copy_fit((*ids)[*n].id, sizeof((*ids)[*n].id), id);
    (*n)++;
    return 0;
}

static int contact_has_id(const SyncId *ids, int n, const char *id) {
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(ids[i].id, id) == 0) {
            return 1;
        }
    }
    return 0;
}

static int contact_fts_text(const json_t *card, char **full, char **emails, char **org, char **notes) {
    json_t *name = json_object_get((json_t *)card, "name");
    json_t *emap = json_object_get((json_t *)card, "emails");
    json_t *omaps = json_object_get((json_t *)card, "organizations");
    json_t *nmap = json_object_get((json_t *)card, "notes");
    const char *key;
    json_t *val;
    char *ebuf = NULL;
    char *obuf = NULL;
    char *nbuf = NULL;
    size_t elen = 0;
    size_t olen = 0;
    size_t nlen = 0;

    *full = NULL;
    *emails = NULL;
    *org = NULL;
    *notes = NULL;
    if (json_is_object(name)) {
        const char *shown = json_string_value(json_object_get(name, "full"));

        if (shown != NULL) {
            *full = strdup(shown);
        }
    }
    if (*full == NULL) {
        *full = strdup("");
    }
    if (json_is_object(emap)) {
        json_object_foreach((json_t *)emap, key, val) {
            const char *addr = json_string_value(json_object_get(val, "address"));
            size_t add;
            char *grown;

            (void)key;
            if (addr == NULL || addr[0] == '\0') {
                continue;
            }
            add = strlen(addr) + (elen > 0 ? 1 : 0);
            grown = realloc(ebuf, elen + add + 1);
            if (grown == NULL) {
                free(*full);
                free(ebuf);
                return -1;
            }
            ebuf = grown;
            if (elen > 0) {
                ebuf[elen++] = ' ';
            }
            memcpy(ebuf + elen, addr, strlen(addr) + 1);
            elen += strlen(addr);
        }
    }
    if (json_is_object(omaps)) {
        json_object_foreach((json_t *)omaps, key, val) {
            const char *shown = json_string_value(json_object_get(val, "name"));
            size_t add;
            char *grown;

            (void)key;
            if (shown == NULL || shown[0] == '\0') {
                continue;
            }
            add = strlen(shown) + (olen > 0 ? 1 : 0);
            grown = realloc(obuf, olen + add + 1);
            if (grown == NULL) {
                free(*full);
                free(ebuf);
                free(obuf);
                return -1;
            }
            obuf = grown;
            if (olen > 0) {
                obuf[olen++] = ' ';
            }
            memcpy(obuf + olen, shown, strlen(shown) + 1);
            olen += strlen(shown);
        }
    }
    if (json_is_object(nmap)) {
        json_object_foreach((json_t *)nmap, key, val) {
            const char *shown = json_string_value(json_object_get(val, "note"));
            size_t add;
            char *grown;

            (void)key;
            if (shown == NULL || shown[0] == '\0') {
                continue;
            }
            add = strlen(shown) + (nlen > 0 ? 1 : 0);
            grown = realloc(nbuf, nlen + add + 1);
            if (grown == NULL) {
                free(*full);
                free(ebuf);
                free(obuf);
                free(nbuf);
                return -1;
            }
            nbuf = grown;
            if (nlen > 0) {
                nbuf[nlen++] = ' ';
            }
            memcpy(nbuf + nlen, shown, strlen(shown) + 1);
            nlen += strlen(shown);
        }
    }
    *emails = ebuf != NULL ? ebuf : strdup("");
    *org = obuf != NULL ? obuf : strdup("");
    *notes = nbuf != NULL ? nbuf : strdup("");
    if (*emails == NULL || *org == NULL || *notes == NULL) {
        free(*full);
        free(*emails);
        free(*org);
        free(*notes);
        return -1;
    }
    return 0;
}

static char *contact_sort_name(const json_t *card, const char *full) {
    json_t *name = json_object_get((json_t *)card, "name");
    json_t *comps;
    const char *surname = NULL;
    const char *given = NULL;
    size_t i;
    char buf[512];
    int wrote;

    if (json_is_object(name)) {
        comps = json_object_get(name, "components");
        if (json_is_array(comps)) {
            for (i = 0; i < json_array_size(comps); i++) {
                json_t *one = json_array_get(comps, i);
                const char *kind = json_string_value(json_object_get(one, "kind"));
                const char *value = json_string_value(json_object_get(one, "value"));

                if (kind == NULL || value == NULL) {
                    continue;
                }
                if (strcmp(kind, "surname") == 0 && surname == NULL) {
                    surname = value;
                } else if (strcmp(kind, "given") == 0 && given == NULL) {
                    given = value;
                }
            }
        }
    }
    if (surname != NULL && given != NULL) {
        wrote = snprintf(buf, sizeof(buf), "%s, %s", surname, given);
    } else if (surname != NULL) {
        wrote = snprintf(buf, sizeof(buf), "%s", surname);
    } else if (given != NULL) {
        wrote = snprintf(buf, sizeof(buf), "%s", given);
    } else {
        wrote = snprintf(buf, sizeof(buf), "%s", full != NULL ? full : "");
    }
    if (wrote < 0 || (size_t)wrote >= sizeof(buf)) {
        return strdup(full != NULL ? full : "");
    }
    return strdup(buf);
}

static char *contact_book_ids(const json_t *card) {
    json_t *map = json_object_get((json_t *)card, "addressBookIds");
    json_t *arr = json_array();
    const char *key;
    json_t *val;
    char *text;

    if (arr == NULL) {
        return NULL;
    }
    if (json_is_object(map)) {
        json_object_foreach((json_t *)map, key, val) {
            if (json_is_true(val) && json_array_append_new(arr, json_string(key)) != 0) {
                json_decref(arr);
                return NULL;
            }
        }
    }
    text = json_dumps(arr, JSON_COMPACT);
    json_decref(arr);
    return text;
}

static char *contact_emails_json(const json_t *card) {
    json_t *map = json_object_get((json_t *)card, "emails");
    json_t *arr = json_array();
    const char *key;
    json_t *val;
    char *text;

    if (arr == NULL) {
        return NULL;
    }
    if (json_is_object(map)) {
        json_object_foreach((json_t *)map, key, val) {
            const char *addr = json_string_value(json_object_get(val, "address"));

            (void)key;
            if (addr != NULL && json_array_append_new(arr, json_string(addr)) != 0) {
                json_decref(arr);
                return NULL;
            }
        }
    }
    text = json_dumps(arr, JSON_COMPACT);
    json_decref(arr);
    return text;
}

static int ascii_equal_ci(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return a == b;
    }
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;

        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static int email_kind_is(const json_t *item, const char *want) {
    json_t *contexts = json_object_get((json_t *)item, "contexts");
    const char *type = json_string_value(json_object_get((json_t *)item, "type"));
    const char *key;
    json_t *val;

    if (type != NULL && ascii_equal_ci(type, want)) {
        return 1;
    }
    if (!json_is_object(contexts)) {
        return 0;
    }
    json_object_foreach(contexts, key, val) {
        if (json_is_true(val) && ascii_equal_ci(key, want)) {
            return 1;
        }
    }
    return 0;
}

static void contact_primary_email(const json_t *card, const json_t *emails, char *out, size_t n) {
    const char *key;
    json_t *val;
    const char *personal = NULL;
    const char *work = NULL;
    const char *first = NULL;
    size_t i;

    if (out == NULL || n == 0) {
        return;
    }
    out[0] = '\0';
    if (json_is_object(json_object_get((json_t *)card, "emails"))) {
        json_object_foreach(json_object_get((json_t *)card, "emails"), key, val) {
            const char *addr = json_string_value(json_object_get(val, "address"));
            json_t *pref = json_object_get(val, "pref");

            (void)key;
            if (addr == NULL || addr[0] == '\0') {
                continue;
            }
            if (json_is_integer(pref) && json_integer_value(pref) == 1) {
                copy_fit(out, n, addr);
                return;
            }
            if (personal == NULL &&
                (email_kind_is(val, "personal") || email_kind_is(val, "home") || email_kind_is(val, "private"))) {
                personal = addr;
            }
            if (work == NULL && email_kind_is(val, "work")) {
                work = addr;
            }
            if (first == NULL) {
                first = addr;
            }
        }
    }
    if (personal != NULL) {
        copy_fit(out, n, personal);
        return;
    }
    if (work != NULL) {
        copy_fit(out, n, work);
        return;
    }
    if (first != NULL) {
        copy_fit(out, n, first);
        return;
    }
    if (json_is_array((json_t *)emails)) {
        for (i = 0; i < json_array_size((json_t *)emails); i++) {
            const char *addr = json_string_value(json_array_get((json_t *)emails, i));

            if (addr != NULL && addr[0] != '\0') {
                copy_fit(out, n, addr);
                return;
            }
        }
    }
}

static int contact_fts_delete_row(sqlite3 *db, int64_t rowid, const char *full, const char *emails, const char *org,
                                  const char *notes) {
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db,
                           "INSERT INTO contact_fts(contact_fts, rowid, full_name, emails, org, notes) "
                           "VALUES('delete', ?, ?, ?, ?, ?)",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    if (sqlite3_bind_int64(stmt, 1, (sqlite3_int64)rowid) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 2, full != NULL ? full : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 3, emails != NULL ? emails : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 4, org != NULL ? org : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 5, notes != NULL ? notes : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        pav_db_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int contact_fts_insert_row(sqlite3 *db, int64_t rowid, const char *full, const char *emails, const char *org,
                                  const char *notes) {
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, "INSERT INTO contact_fts(rowid, full_name, emails, org, notes) VALUES(?, ?, ?, ?, ?)", -1,
                           &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    if (sqlite3_bind_int64(stmt, 1, (sqlite3_int64)rowid) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 2, full != NULL ? full : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 3, emails != NULL ? emails : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 4, org != NULL ? org : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 5, notes != NULL ? notes : "", -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        pav_db_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int contact_old_fts(sqlite3 *db, const char *ra_id, const char *id, int64_t *rowid, char **full, char **emails,
                           char **org, char **notes, char **card_json) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    *rowid = 0;
    *full = NULL;
    *emails = NULL;
    *org = NULL;
    *notes = NULL;
    *card_json = NULL;
    if (sqlite3_prepare_v2(db, "SELECT rowid, card_json FROM contact WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        json_t *card;
        const char *json = (const char *)sqlite3_column_text(stmt, 1);

        *rowid = sqlite3_column_int64(stmt, 0);
        *card_json = strdup(json != NULL ? json : "{}");
        sqlite3_finalize(stmt);
        card = *card_json != NULL ? json_loads(*card_json, 0, NULL) : NULL;
        if (contact_fts_text(card, full, emails, org, notes) != 0) {
            json_decref(card);
            return -1;
        }
        json_decref(card);
        return 1;
    }
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? 0 : -1;
}

typedef struct ContactWrite {
    char ra_id[256];
    int64_t now_ms;
    int books_full;
    int prune_cards;
    int clear_ab;
    int clear_card;
    char ab_state[128];
    char card_state[128];
    BookRow *books;
    int book_n;
    CardRow *cards;
    int card_n;
    SyncId *ab_destroyed;
    int ab_destroyed_n;
    SyncId *card_destroyed;
    int card_destroyed_n;
    SyncId *keep;
    int keep_n;
    int missing;
    int changed;
} ContactWrite;

static int write_contact_job(void *ctx, sqlite3 *db) {
    ContactWrite *w = ctx;
    sqlite3_stmt *stmt = NULL;
    int i;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM remote_account WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, w->ra_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        w->missing = 1;
        return 0;
    }
    sqlite3_finalize(stmt);
    if (w->clear_ab) {
        if (pav_db_prepare(db, "sync.ab_clear", "DELETE FROM addressbook WHERE ra_id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || step_done(stmt) != 0) {
            return -1;
        }
        if (pav_db_prepare(db, "sync.state_del", "DELETE FROM sync_state WHERE ra_id = ? AND type = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, "AddressBook") != 0 ||
            step_done(stmt) != 0) {
            return -1;
        }
    }
    if (w->clear_card) {
        sqlite3_stmt *scan = NULL;

        if (sqlite3_prepare_v2(db, "SELECT rowid, card_json, full_name FROM contact WHERE ra_id = ?", -1, &scan, NULL) !=
            SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(scan, 1, w->ra_id, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(scan) == SQLITE_ROW) {
            int64_t rowid = sqlite3_column_int64(scan, 0);
            const char *json = (const char *)sqlite3_column_text(scan, 1);
            json_t *card = json != NULL ? json_loads(json, 0, NULL) : NULL;
            char *full = NULL;
            char *emails = NULL;
            char *org = NULL;
            char *notes = NULL;

            if (contact_fts_text(card, &full, &emails, &org, &notes) == 0) {
                (void)contact_fts_delete_row(db, rowid, full, emails, org, notes);
            }
            json_decref(card);
            free(full);
            free(emails);
            free(org);
            free(notes);
        }
        sqlite3_finalize(scan);
        if (pav_db_prepare(db, "sync.card_clear", "DELETE FROM contact WHERE ra_id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || step_done(stmt) != 0) {
            return -1;
        }
        if (pav_db_prepare(db, "sync.state_del", "DELETE FROM sync_state WHERE ra_id = ? AND type = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, "ContactCard") != 0 ||
            step_done(stmt) != 0) {
            return -1;
        }
    }
    for (i = 0; i < w->book_n; i++) {
        if (pav_db_prepare(db, "sync.ab_upsert",
                           "INSERT INTO addressbook (ra_id, id, name, is_default, my_rights) VALUES (?, ?, ?, ?, ?) "
                           "ON CONFLICT(ra_id, id) DO UPDATE SET name = excluded.name, is_default = excluded.is_default, "
                           "my_rights = excluded.my_rights",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, w->books[i].id) != 0 ||
            pav_db_bind_text(stmt, 3, w->books[i].name) != 0 || pav_db_bind_int(stmt, 4, w->books[i].is_default) != 0 ||
            pav_db_bind_text(stmt, 5, w->books[i].my_rights) != 0 || step_done(stmt) != 0) {
            return -1;
        }
        w->changed = 1;
    }
    if (w->books_full) {
        sqlite3_stmt *scan = NULL;

        if (sqlite3_prepare_v2(db, "SELECT id FROM addressbook WHERE ra_id = ?", -1, &scan, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(scan, 1, w->ra_id, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(scan) == SQLITE_ROW) {
            const char *id = (const char *)sqlite3_column_text(scan, 0);
            int keep = 0;
            int b;

            for (b = 0; b < w->book_n; b++) {
                if (id != NULL && strcmp(w->books[b].id, id) == 0) {
                    keep = 1;
                    break;
                }
            }
            if (!keep && id != NULL) {
                if (pav_db_prepare(db, "sync.ab_del", "DELETE FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
                    pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, id) != 0 ||
                    step_done(stmt) != 0) {
                    sqlite3_finalize(scan);
                    return -1;
                }
                w->changed = 1;
            }
        }
        sqlite3_finalize(scan);
    }
    for (i = 0; i < w->ab_destroyed_n; i++) {
        if (pav_db_prepare(db, "sync.ab_del", "DELETE FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, w->ab_destroyed[i].id) != 0 ||
            step_done(stmt) != 0) {
            return -1;
        }
        w->changed = 1;
    }
    for (i = 0; i < w->card_n; i++) {
        json_t *card = json_loads(w->cards[i].card_json, 0, NULL);
        char *full = NULL;
        char *emails_txt = NULL;
        char *org = NULL;
        char *notes = NULL;
        char *sort = NULL;
        char *books = NULL;
        char *emails = NULL;
        const char *uid;
        int64_t created;
        int64_t updated;
        int64_t old_row = 0;
        char *old_full = NULL;
        char *old_emails = NULL;
        char *old_org = NULL;
        char *old_notes = NULL;
        char *old_card = NULL;
        int had;

        if (!json_is_object(card) || contact_fts_text(card, &full, &emails_txt, &org, &notes) != 0) {
            json_decref(card);
            free(full);
            free(emails_txt);
            free(org);
            free(notes);
            return -1;
        }
        sort = contact_sort_name(card, full);
        books = contact_book_ids(card);
        emails = contact_emails_json(card);
        uid = json_string_value(json_object_get(card, "uid"));
        created = utc_date_ms(json_string_value(json_object_get(card, "created")));
        updated = utc_date_ms(json_string_value(json_object_get(card, "updated")));
        if (created <= 0) {
            created = w->now_ms;
        }
        if (updated <= 0) {
            updated = created;
        }
        had = contact_old_fts(db, w->ra_id, w->cards[i].id, &old_row, &old_full, &old_emails, &old_org, &old_notes,
                              &old_card);
        if (had < 0 || sort == NULL || books == NULL || emails == NULL) {
            json_decref(card);
            free(full);
            free(emails_txt);
            free(org);
            free(notes);
            free(sort);
            free(books);
            free(emails);
            free(old_full);
            free(old_emails);
            free(old_org);
            free(old_notes);
            free(old_card);
            return -1;
        }
        if (had) {
            if (contact_fts_delete_row(db, old_row, old_full, old_emails, old_org, old_notes) != 0) {
                json_decref(card);
                free(full);
                free(emails_txt);
                free(org);
                free(notes);
                free(sort);
                free(books);
                free(emails);
                free(old_full);
                free(old_emails);
                free(old_org);
                free(old_notes);
                free(old_card);
                return -1;
            }
        }
        if (pav_db_prepare(db, "sync.card_upsert",
                           "INSERT INTO contact (ra_id, id, book_ids, uid, full_name, sort_name, emails_json, card_json, "
                           "allow_remote, created, updated) VALUES (?, ?, ?, ?, ?, ?, ?, ?, 0, ?, ?) "
                           "ON CONFLICT(ra_id, id) DO UPDATE SET book_ids = excluded.book_ids, uid = excluded.uid, "
                           "full_name = excluded.full_name, sort_name = excluded.sort_name, emails_json = excluded.emails_json, "
                           "card_json = excluded.card_json, created = excluded.created, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, w->cards[i].id) != 0 ||
            pav_db_bind_text(stmt, 3, books) != 0 || pav_db_bind_text(stmt, 4, uid) != 0 ||
            pav_db_bind_text(stmt, 5, full) != 0 || pav_db_bind_text(stmt, 6, sort) != 0 ||
            pav_db_bind_text(stmt, 7, emails) != 0 || pav_db_bind_text(stmt, 8, w->cards[i].card_json) != 0 ||
            pav_db_bind_int64(stmt, 9, created) != 0 || pav_db_bind_int64(stmt, 10, updated) != 0 ||
            step_done(stmt) != 0) {
            json_decref(card);
            free(full);
            free(emails_txt);
            free(org);
            free(notes);
            free(sort);
            free(books);
            free(emails);
            free(old_full);
            free(old_emails);
            free(old_org);
            free(old_notes);
            free(old_card);
            return -1;
        }
        if (!had) {
            old_row = sqlite3_last_insert_rowid(db);
        }
        if (contact_fts_insert_row(db, old_row, full, emails_txt, org, notes) != 0) {
            json_decref(card);
            free(full);
            free(emails_txt);
            free(org);
            free(notes);
            free(sort);
            free(books);
            free(emails);
            free(old_full);
            free(old_emails);
            free(old_org);
            free(old_notes);
            free(old_card);
            return -1;
        }
        json_decref(card);
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        free(sort);
        free(books);
        free(emails);
        free(old_full);
        free(old_emails);
        free(old_org);
        free(old_notes);
        free(old_card);
        w->changed = 1;
    }
    for (i = 0; i < w->card_destroyed_n; i++) {
        int64_t rowid = 0;
        char *full = NULL;
        char *emails = NULL;
        char *org = NULL;
        char *notes = NULL;
        char *card_json = NULL;
        int had = contact_old_fts(db, w->ra_id, w->card_destroyed[i].id, &rowid, &full, &emails, &org, &notes, &card_json);

        if (had > 0) {
            (void)contact_fts_delete_row(db, rowid, full, emails, org, notes);
            if (pav_db_prepare(db, "sync.card_del", "DELETE FROM contact WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
                pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, w->card_destroyed[i].id) != 0 ||
                step_done(stmt) != 0) {
                free(full);
                free(emails);
                free(org);
                free(notes);
                free(card_json);
                return -1;
            }
            w->changed = 1;
        }
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(card_json);
    }
    if (w->prune_cards && w->keep != NULL) {
        sqlite3_stmt *scan = NULL;

        if (sqlite3_prepare_v2(db, "SELECT id FROM contact WHERE ra_id = ?", -1, &scan, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(scan, 1, w->ra_id, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(scan) == SQLITE_ROW) {
            const char *id = (const char *)sqlite3_column_text(scan, 0);

            if (id != NULL && !contact_has_id(w->keep, w->keep_n, id)) {
                int64_t rowid = 0;
                char *full = NULL;
                char *emails = NULL;
                char *org = NULL;
                char *notes = NULL;
                char *card_json = NULL;

                if (contact_old_fts(db, w->ra_id, id, &rowid, &full, &emails, &org, &notes, &card_json) > 0) {
                    (void)contact_fts_delete_row(db, rowid, full, emails, org, notes);
                }
                free(full);
                free(emails);
                free(org);
                free(notes);
                free(card_json);
                if (pav_db_prepare(db, "sync.card_del", "DELETE FROM contact WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
                    pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, id) != 0 ||
                    step_done(stmt) != 0) {
                    sqlite3_finalize(scan);
                    return -1;
                }
                w->changed = 1;
            }
        }
        sqlite3_finalize(scan);
    }
    if (w->ab_state[0] != '\0' && !w->clear_ab) {
        if (pav_db_prepare(db, "sync.state_upsert",
                           "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, ?, ?, ?) "
                           "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, "AddressBook") != 0 ||
            pav_db_bind_text(stmt, 3, w->ab_state) != 0 || pav_db_bind_int64(stmt, 4, w->now_ms) != 0 ||
            step_done(stmt) != 0) {
            return -1;
        }
    }
    if (w->card_state[0] != '\0' && !w->clear_card) {
        if (pav_db_prepare(db, "sync.state_upsert",
                           "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, ?, ?, ?) "
                           "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, w->ra_id) != 0 || pav_db_bind_text(stmt, 2, "ContactCard") != 0 ||
            pav_db_bind_text(stmt, 3, w->card_state) != 0 || pav_db_bind_int64(stmt, 4, w->now_ms) != 0 ||
            step_done(stmt) != 0) {
            return -1;
        }
    }
    return 0;
}

static int contact_append_pct(char *out, size_t len, size_t *o, const char *value) {
    static const char *hex = "0123456789ABCDEF";
    size_t i;

    for (i = 0; value[i] != '\0'; i++) {
        unsigned char c = (unsigned char)value[i];

        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            if (*o + 1 >= len) {
                return -1;
            }
            out[(*o)++] = (char)c;
        } else {
            if (*o + 3 >= len) {
                return -1;
            }
            out[(*o)++] = '%';
            out[(*o)++] = hex[c >> 4];
            out[(*o)++] = hex[c & 15];
        }
    }
    out[*o] = '\0';
    return 0;
}

static int contact_download_url(char *out, size_t len, const char *templ, const char *account, const char *blob) {
    size_t i = 0;
    size_t o = 0;
    int saw = 0;

    if (templ == NULL || templ[0] == '\0' || account == NULL || blob == NULL || blob[0] == '\0') {
        return -1;
    }
    out[0] = '\0';
    while (templ[i] != '\0') {
        const char *key = NULL;
        const char *value = NULL;
        size_t key_n = 0;

        if (templ[i] == '{') {
            if (strncmp(templ + i, "{accountId}", 11) == 0) {
                key = "{accountId}";
                key_n = 11;
                value = account;
            } else if (strncmp(templ + i, "{blobId}", 8) == 0) {
                key = "{blobId}";
                key_n = 8;
                value = blob;
            } else if (strncmp(templ + i, "{name}", 6) == 0) {
                key = "{name}";
                key_n = 6;
                value = "photo";
            } else if (strncmp(templ + i, "{type}", 6) == 0) {
                key = "{type}";
                key_n = 6;
                value = "application/octet-stream";
            }
        }
        if (key != NULL) {
            saw = 1;
            if (contact_append_pct(out, len, &o, value) != 0) {
                return -1;
            }
            i += key_n;
            continue;
        }
        if (o + 1 >= len) {
            return -1;
        }
        out[o++] = templ[i++];
        out[o] = '\0';
    }
    if (!saw) {
        if (o + 1 >= len) {
            return -1;
        }
        out[o++] = '/';
        out[o] = '\0';
        if (contact_append_pct(out, len, &o, account) != 0 || o + 1 >= len) {
            return -1;
        }
        out[o++] = '/';
        out[o] = '\0';
        if (contact_append_pct(out, len, &o, blob) != 0) {
            return -1;
        }
        if (o + 6 >= len) {
            return -1;
        }
        memcpy(out + o, "/photo", 7);
    }
    return out[0] != '\0' ? 0 : -1;
}

static int contact_collect_photos(const char *ra_id, SyncId **out, int *out_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int rc;

    *out = NULL;
    *out_n = 0;
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read), "SELECT card_json FROM contact WHERE ra_id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        pav_db_read_end(read);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *text = (const char *)sqlite3_column_text(stmt, 0);
        json_t *card = text != NULL ? json_loads(text, 0, NULL) : NULL;
        json_t *photos = json_object_get(card, "photos");
        const char *key;
        json_t *val;

        if (json_is_object(photos)) {
            json_object_foreach(photos, key, val) {
                const char *blob = json_string_value(json_object_get(val, "blobId"));

                (void)key;
                if (blob != NULL && blob[0] != '\0' && !pav_blob_exists(ra_id, blob) &&
                    !contact_has_id(*out, *out_n, blob) && contact_note_id(out, out_n, blob) != 0) {
                    json_decref(card);
                    sqlite3_finalize(stmt);
                    pav_db_read_end(read);
                    return -1;
                }
            }
        }
        json_decref(card);
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    return rc == SQLITE_DONE || rc == SQLITE_ROW ? 0 : -1;
}

static json_t *contact_ids_array(const SyncId *ids, int n) {
    json_t *arr = json_array();
    int i;

    if (arr == NULL) {
        return NULL;
    }
    for (i = 0; i < n; i++) {
        if (json_array_append_new(arr, json_string(ids[i].id)) != 0) {
            json_decref(arr);
            return NULL;
        }
    }
    return arr;
}

static char *build_contacts_body(SupRemote *remote, ContactWalk *w, int limit) {
    json_t *root = json_object();
    json_t *using = json_array();
    json_t *calls = json_array();
    json_t *args;
    char *text = NULL;

    if (root == NULL || using == NULL || calls == NULL ||
        json_array_append_new(using, json_string("urn:ietf:params:jmap:core")) != 0 ||
        json_array_append_new(using, json_string(PAV_CONTACTS_URN)) != 0 || put_json(root, "using", using) != 0) {
        json_decref(root);
        json_decref(using);
        json_decref(calls);
        return NULL;
    }
    if (w->phase == CONTACT_PHASE_GET) {
        if (w->ab_fetch_n > 0) {
            args = json_object();
            if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
                put_json(args, "ids", contact_ids_array(w->ab_fetch, w->ab_fetch_n)) != 0 ||
                append_method(calls, "AddressBook/get", args, "ag") != 0) {
                json_decref(calls);
                json_decref(root);
                return NULL;
            }
        }
        if (w->fetch_n > 0) {
            args = json_object();
            if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
                put_json(args, "ids", contact_ids_array(w->fetch, w->fetch_n)) != 0 ||
                append_method(calls, "ContactCard/get", args, "cg") != 0) {
                json_decref(calls);
                json_decref(root);
                return NULL;
            }
        }
    } else if (w->initial) {
        args = json_object();
        if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
            put_json(args, "ids", json_null()) != 0 || append_method(calls, "AddressBook/get", args, "ab") != 0) {
            json_decref(calls);
            json_decref(root);
            return NULL;
        }
        args = json_object();
        if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
            put_json(args, "position", json_integer(w->card_pos)) != 0 ||
            put_json(args, "limit", json_integer(limit)) != 0 || put_json(args, "calculateTotal", json_true()) != 0 ||
            append_method(calls, "ContactCard/query", args, "cq") != 0) {
            json_decref(calls);
            json_decref(root);
            return NULL;
        }
    } else {
        args = json_object();
        if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
            put_json(args, "sinceState", json_string(w->ab_state)) != 0 ||
            put_json(args, "maxChanges", json_integer(limit)) != 0 ||
            append_method(calls, "AddressBook/changes", args, "ac") != 0) {
            json_decref(calls);
            json_decref(root);
            return NULL;
        }
        args = json_object();
        if (args == NULL || put_json(args, "accountId", json_string(remote->jmap_id)) != 0 ||
            put_json(args, "sinceState", json_string(w->card_state)) != 0 ||
            put_json(args, "maxChanges", json_integer(limit)) != 0 ||
            append_method(calls, "ContactCard/changes", args, "cc") != 0) {
            json_decref(calls);
            json_decref(root);
            return NULL;
        }
    }
    if (put_json(root, "methodCalls", calls) != 0 || put_json(root, "RequestId", json_string("pav-s1")) != 0) {
        json_decref(root);
        return NULL;
    }
    text = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return text;
}

static int parse_id_list(json_t *arr, SyncId **out, int *out_n) {
    size_t i;

    *out = NULL;
    *out_n = 0;
    if (!json_is_array(arr)) {
        return 0;
    }
    for (i = 0; i < json_array_size(arr); i++) {
        const char *id = json_string_value(json_array_get(arr, i));

        if (id != NULL && contact_note_id(out, out_n, id) != 0) {
            return -1;
        }
    }
    return 0;
}

static int reduce_contacts(const char *body, size_t len, ContactResult *r) {
    json_t *root;
    json_t *responses;
    size_t i;

    root = json_loadb(body, len, 0, NULL);
    responses = json_object_get(root, "methodResponses");
    if (!json_is_array(responses)) {
        json_decref(root);
        return -1;
    }
    for (i = 0; i < json_array_size(responses); i++) {
        json_t *one = json_array_get(responses, i);
        const char *name = json_string_value(json_array_get(one, 0));
        json_t *args = json_array_get(one, 1);
        const char *err;

        if (name == NULL || !json_is_object(args)) {
            json_decref(root);
            return -1;
        }
        if (strcmp(name, "error") == 0) {
            err = json_string_value(json_object_get(args, "type"));
            if (err == NULL) {
                err = json_string_value(json_object_get(args, "code"));
            }
            if (err != NULL && strcmp(err, "cannotCalculateChanges") == 0) {
                r->ab_resync = 1;
                r->card_resync = 1;
            } else {
                r->method_error = 1;
                copy_fit(r->detail, sizeof(r->detail), err != NULL ? err : "request rejected");
            }
            continue;
        }
        if (strcmp(name, "AddressBook/get") == 0) {
            json_t *list = json_object_get(args, "list");
            const char *state = json_string_value(json_object_get(args, "state"));
            size_t b;

            if (state != NULL) {
                copy_fit(r->ab_state, sizeof(r->ab_state), state);
            }
            if (json_is_array(list)) {
                r->books = calloc(json_array_size(list), sizeof(*r->books));
                if (r->books == NULL && json_array_size(list) > 0) {
                    json_decref(root);
                    return -1;
                }
                for (b = 0; b < json_array_size(list); b++) {
                    json_t *book = json_array_get(list, b);
                    const char *id = json_string_value(json_object_get(book, "id"));
                    const char *nm = json_string_value(json_object_get(book, "name"));
                    json_t *rights = json_object_get(book, "myRights");

                    if (id == NULL || !copy_fit(r->books[r->book_n].id, sizeof(r->books[r->book_n].id), id)) {
                        continue;
                    }
                    copy_fit(r->books[r->book_n].name, sizeof(r->books[r->book_n].name), nm != NULL ? nm : "");
                    r->books[r->book_n].is_default = json_is_true(json_object_get(book, "isDefault")) ? 1 : 0;
                    r->books[r->book_n].my_rights = json_is_object(rights) ? json_dumps(rights, JSON_COMPACT) : NULL;
                    r->book_n++;
                }
            }
        } else if (strcmp(name, "ContactCard/query") == 0) {
            json_t *total = json_object_get(args, "total");

            r->query_total = json_is_integer(total) ? (int)json_integer_value(total) : -1;
            if (parse_id_list(json_object_get(args, "ids"), &r->query_ids, &r->query_n) != 0) {
                json_decref(root);
                return -1;
            }
        } else if (strcmp(name, "ContactCard/get") == 0) {
            json_t *list = json_object_get(args, "list");
            const char *state = json_string_value(json_object_get(args, "state"));
            size_t c;

            if (state != NULL) {
                copy_fit(r->card_state, sizeof(r->card_state), state);
            }
            if (json_is_array(list)) {
                r->cards = calloc(json_array_size(list), sizeof(*r->cards));
                if (r->cards == NULL && json_array_size(list) > 0) {
                    json_decref(root);
                    return -1;
                }
                for (c = 0; c < json_array_size(list); c++) {
                    json_t *card = json_array_get(list, c);
                    const char *id = json_string_value(json_object_get(card, "id"));

                    if (id == NULL || !copy_fit(r->cards[r->card_n].id, sizeof(r->cards[r->card_n].id), id)) {
                        continue;
                    }
                    r->cards[r->card_n].card_json = json_dumps(card, JSON_COMPACT);
                    if (r->cards[r->card_n].card_json == NULL) {
                        json_decref(root);
                        return -1;
                    }
                    r->card_n++;
                }
            }
        } else if (strcmp(name, "AddressBook/changes") == 0 || strcmp(name, "ContactCard/changes") == 0) {
            const char *state = json_string_value(json_object_get(args, "newState"));
            int more = json_is_true(json_object_get(args, "hasMoreChanges"));
            SyncId *created = NULL;
            SyncId *updated = NULL;
            int created_n = 0;
            int updated_n = 0;
            int k;

            if (parse_id_list(json_object_get(args, "created"), &created, &created_n) != 0 ||
                parse_id_list(json_object_get(args, "updated"), &updated, &updated_n) != 0) {
                free(created);
                free(updated);
                json_decref(root);
                return -1;
            }
            if (strcmp(name, "AddressBook/changes") == 0) {
                if (state != NULL) {
                    copy_fit(r->ab_state, sizeof(r->ab_state), state);
                }
                r->ab_more = more;
                if (parse_id_list(json_object_get(args, "destroyed"), &r->ab_destroyed, &r->ab_destroyed_n) != 0) {
                    free(created);
                    free(updated);
                    json_decref(root);
                    return -1;
                }
                for (k = 0; k < created_n; k++) {
                    if (contact_note_id(&r->ab_fetch, &r->ab_fetch_n, created[k].id) != 0) {
                        free(created);
                        free(updated);
                        json_decref(root);
                        return -1;
                    }
                }
                for (k = 0; k < updated_n; k++) {
                    if (contact_note_id(&r->ab_fetch, &r->ab_fetch_n, updated[k].id) != 0) {
                        free(created);
                        free(updated);
                        json_decref(root);
                        return -1;
                    }
                }
            } else {
                if (state != NULL) {
                    copy_fit(r->card_state, sizeof(r->card_state), state);
                }
                r->card_more = more;
                if (parse_id_list(json_object_get(args, "destroyed"), &r->card_destroyed, &r->card_destroyed_n) != 0) {
                    free(created);
                    free(updated);
                    json_decref(root);
                    return -1;
                }
                for (k = 0; k < created_n; k++) {
                    if (contact_note_id(&r->card_fetch, &r->card_fetch_n, created[k].id) != 0) {
                        free(created);
                        free(updated);
                        json_decref(root);
                        return -1;
                    }
                }
                for (k = 0; k < updated_n; k++) {
                    if (contact_note_id(&r->card_fetch, &r->card_fetch_n, updated[k].id) != 0) {
                        free(created);
                        free(updated);
                        json_decref(root);
                        return -1;
                    }
                }
            }
            free(created);
            free(updated);
        }
    }
    json_decref(root);
    return 0;
}

static SyncReq *make_contacts_req(PavSup *s, SupRemote *remote, char *body) {
    SyncReq *req = calloc(1, sizeof(*req));

    if (req == NULL) {
        free(body);
        return NULL;
    }
    atomic_init(&req->refs, 2);
    req->kind = PAV_SYNC_KIND_CONTACTS;
    req->generation = s->generation;
    req->body = body;
    copy_fit(req->account_id, sizeof(req->account_id), s->account_id);
    copy_fit(req->url, sizeof(req->url), s->api_url);
    copy_fit(req->ca_file, sizeof(req->ca_file), s->ca_file);
    copy_fit(req->keyring_user, sizeof(req->keyring_user), s->keyring_user);
    copy_fit(req->username, sizeof(req->username), s->username);
    copy_fit(req->auth_method, sizeof(req->auth_method), s->auth);
    copy_fit(req->ra_id, sizeof(req->ra_id), remote->ra_id);
    copy_fit(req->jmap_id, sizeof(req->jmap_id), remote->jmap_id);
    req->req.method = "POST";
    req->req.url = req->url;
    req->req.account_id = req->account_id;
    req->req.keyring_user = req->keyring_user;
    req->req.username = req->username;
    req->req.auth_method = req->auth_method;
    req->req.ca_file = req->ca_file[0] != '\0' ? req->ca_file : NULL;
    req->req.body = req->body;
    req->req.body_len = body != NULL ? strlen(body) : 0;
    req->req.headers = json_pack("{s:s}", "Content-Type", "application/json");
    req->req.on_done = sync_on_done;
    req->req.user = req;
    if (req->req.headers == NULL) {
        free(req->body);
        free(req);
        return NULL;
    }
    return req;
}

static void submit_contacts_req(PavSup *s, SyncReq *req) {
    int wake = 0;

    pthread_mutex_lock(&g_sync_mu);
    if (g_sync_stop || !s->enabled) {
        pthread_mutex_unlock(&g_sync_mu);
        sync_req_release(req);
        sync_req_release(req);
        return;
    }
    wake = drop_inflight(s);
    req->generation = s->generation;
    s->inflight = req;
    pthread_mutex_unlock(&g_sync_mu);
    wake_cancelled(wake);
    if (pav_net_request(&req->req) != 0) {
        fail_submit(s, req);
    }
}

static void start_contacts_photo(PavSup *s, SupRemote *remote);
static void start_contacts_request(PavSup *s, SupRemote *remote);

static void finish_contacts_remote(PavSup *s, SupRemote *remote) {
    ContactWalk *w = remote != NULL ? remote->contacts : NULL;

    if (w != NULL && w->changed) {
        json_t *obj = json_pack("{s:s}", "accountId", s->account_id);
        char *text = obj != NULL ? json_dumps(obj, JSON_COMPACT) : NULL;

        json_decref(obj);
        if (text != NULL) {
            pav_event_post("contacts.changed", text);
            free(text);
        }
    }
    clear_contact_walk(remote);
    begin_remote(s, remote != NULL ? remote->next : NULL);
}

static void start_contacts_photo(PavSup *s, SupRemote *remote) {
    ContactWalk *w = remote->contacts;
    SyncReq *req;
    char url[2048];

    if (w == NULL) {
        finish_contacts_remote(s, remote);
        return;
    }
    while (w->photo_i < w->photo_n && pav_blob_exists(remote->ra_id, w->photos[w->photo_i].id)) {
        w->photo_i++;
    }
    if (w->photo_i >= w->photo_n || s->download_url[0] == '\0') {
        finish_contacts_remote(s, remote);
        return;
    }
    if (contact_download_url(url, sizeof(url), s->download_url, remote->jmap_id, w->photos[w->photo_i].id) != 0) {
        w->photo_i++;
        start_contacts_photo(s, remote);
        return;
    }
    req = calloc(1, sizeof(*req));
    if (req == NULL) {
        finish_contacts_remote(s, remote);
        return;
    }
    atomic_init(&req->refs, 2);
    req->kind = PAV_SYNC_KIND_CONTACT_BLOB;
    req->generation = s->generation;
    copy_fit(req->account_id, sizeof(req->account_id), s->account_id);
    copy_fit(req->url, sizeof(req->url), url);
    copy_fit(req->ca_file, sizeof(req->ca_file), s->ca_file);
    copy_fit(req->keyring_user, sizeof(req->keyring_user), s->keyring_user);
    copy_fit(req->username, sizeof(req->username), s->username);
    copy_fit(req->auth_method, sizeof(req->auth_method), s->auth);
    copy_fit(req->ra_id, sizeof(req->ra_id), remote->ra_id);
    copy_fit(req->jmap_id, sizeof(req->jmap_id), remote->jmap_id);
    copy_fit(req->photo_blob, sizeof(req->photo_blob), w->photos[w->photo_i].id);
    req->req.method = "GET";
    req->req.url = req->url;
    req->req.account_id = req->account_id;
    req->req.keyring_user = req->keyring_user;
    req->req.username = req->username;
    req->req.auth_method = req->auth_method;
    req->req.ca_file = req->ca_file[0] != '\0' ? req->ca_file : NULL;
    req->req.on_done = sync_on_done;
    req->req.user = req;
    submit_contacts_req(s, req);
}

static void start_contacts_request(PavSup *s, SupRemote *remote) {
    ContactWalk *w = remote->contacts;
    char *body;
    SyncReq *req;
    int limit;

    if (w == NULL) {
        finish_contacts_remote(s, remote);
        return;
    }
    if (w->phase == CONTACT_PHASE_PHOTO) {
        start_contacts_photo(s, remote);
        return;
    }
    w->pages++;
    if (w->pages > PAV_SYNC_LIST_MAX) {
        publish_state(s, "error:server", "too many contacts", 0, PAV_ACT_FAILED);
        return;
    }
    limit = session_get_limit(s->account_id);
    body = build_contacts_body(remote, w, limit);
    if (body == NULL) {
        publish_state(s, "offline", "offline", 1, PAV_ACT_FAILED);
        return;
    }
    req = make_contacts_req(s, remote, body);
    if (req == NULL) {
        publish_state(s, "offline", "offline", 1, PAV_ACT_FAILED);
        return;
    }
    if (s->contacts_activity_id > 0) {
        pav_activity_progress(s->contacts_activity_id, 0, -1, NULL, "Contacts");
    }
    submit_contacts_req(s, req);
}

static void begin_contacts_activity(PavSup *s) {
    char title[200];
    int64_t id;

    if (s->contacts_activity_id > 0) {
        return;
    }
    if (!copy_fit(title, sizeof(title), s->name[0] != '\0' ? s->name : "Contacts sync") || title[0] == '\0') {
        copy_fit(title, sizeof(title), "Contacts sync");
    }
    id = pav_activity_begin("sync.contacts", s->account_id, title, 1, 0);
    if (id > 0) {
        pav_activity_progress(id, 0, -1, NULL, "Contacts");
    }
    s->contacts_activity_id = id;
}

static void begin_contacts(PavSup *s, SupRemote *remote) {
    ContactWalk *w;
    char ab[128];
    char card[128];

    if (remote == NULL) {
        finish_sync_ok(s);
        return;
    }
    if (!remote->has_contacts || !account_wants_contacts(s->account_id)) {
        begin_remote(s, remote->next);
        return;
    }
    if (s->saw_contacts == 0) {
        begin_contacts_activity(s);
        s->saw_contacts = 1;
    }
    load_contact_states(remote->ra_id, ab, sizeof(ab), card, sizeof(card));
    clear_contact_walk(remote);
    w = calloc(1, sizeof(*w));
    if (w == NULL) {
        publish_state(s, "offline", "offline", 1, PAV_ACT_FAILED);
        return;
    }
    w->card_total = -1;
    copy_fit(w->ab_state, sizeof(w->ab_state), ab);
    copy_fit(w->card_state, sizeof(w->card_state), card);
    w->initial = (ab[0] == '\0' || card[0] == '\0' || remote->force_ab_get || remote->force_card_get) ? 1 : 0;
    remote->force_ab_get = 0;
    remote->force_card_get = 0;
    w->phase = CONTACT_PHASE_HEAD;
    remote->contacts = w;
    publish_state(s, "syncing", "Contacts", 0, 0);
    start_contacts_request(s, remote);
}

static void contacts_on_done(SyncReq *owned, int stopped) {
    ContactResult *result;

    if (stopped) {
        release_outputs(&owned->req);
        sync_req_release(owned);
        return;
    }
    result = calloc(1, sizeof(*result));
    if (result == NULL) {
        release_outputs(&owned->req);
        sync_req_release(owned);
        return;
    }
    result->kind = owned->kind;
    copy_fit(result->account_id, sizeof(result->account_id), owned->account_id);
    copy_fit(result->ra_id, sizeof(result->ra_id), owned->ra_id);
    result->generation = owned->generation;
    result->status = owned->req.status_code;
    result->auth_rc = owned->req.auth_rc;
    result->query_total = -1;
    if (owned->kind == PAV_SYNC_KIND_CONTACT_BLOB) {
        result->photo = 1;
        copy_fit(result->photo_blob, sizeof(result->photo_blob), owned->photo_blob);
        if (result->status == 200 && owned->req.body_out != NULL && owned->req.body_out_len > 0 &&
            owned->req.body_out_len <= PAV_SYNC_PHOTO_MAX) {
            result->photo_bytes = malloc(owned->req.body_out_len);
            if (result->photo_bytes != NULL) {
                memcpy(result->photo_bytes, owned->req.body_out, owned->req.body_out_len);
                result->photo_len = owned->req.body_out_len;
            }
        }
    } else if (result->status == 200 && owned->req.body_out != NULL && owned->req.body_out_len > 0 &&
               owned->req.body_out_len <= PAV_SYNC_CONTACTS_MAX) {
        if (reduce_contacts(owned->req.body_out, owned->req.body_out_len, result) != 0 && !result->method_error) {
            result->method_error = 1;
            copy_fit(result->detail, sizeof(result->detail), "not a jmap response");
        }
    } else if (result->status == 200) {
        result->method_error = 1;
        copy_fit(result->detail, sizeof(result->detail),
                 owned->req.body_out_len > PAV_SYNC_CONTACTS_MAX ? "response too large" : "not a jmap response");
    }
    if (sync_stopped() || pav_core_post_sync(result) != 0) {
        free_contacts_result(result);
    }
    release_outputs(&owned->req);
    sync_req_release(owned);
}

static void contacts_result_ids(const void *result, const char **account_id, uint64_t *generation) {
    const ContactResult *r = result;

    *account_id = r->account_id;
    *generation = r->generation;
}

static void apply_contacts(PavSup *s, void *result) {
    ContactResult *r = result;
    SupRemote *remote = find_remote(s, r->ra_id);
    ContactWalk *w;
    ContactWrite job;
    int i;

    if (remote == NULL || remote->contacts == NULL) {
        publish_state(s, "error:server", "request rejected", 0, PAV_ACT_FAILED);
        return;
    }
    w = remote->contacts;
    if (fail_type_transport(s, r->auth_rc, r->status, r->detail)) {
        return;
    }
    if (r->photo) {
        if (r->photo_bytes != NULL && r->photo_len > 0) {
            (void)pav_blob_write(remote->ra_id, r->photo_blob, r->photo_bytes, r->photo_len);
        }
        w->photo_i++;
        start_contacts_photo(s, remote);
        return;
    }
    if (r->method_error) {
        publish_state(s, "error:server", r->detail[0] != '\0' ? r->detail : "request rejected", 0, PAV_ACT_FAILED);
        return;
    }
    if ((r->ab_resync || r->card_resync) && (w->ab_resyncs >= 1 || w->card_resyncs >= 1)) {
        publish_state(s, "error:server", "cannot calculate changes", 0, PAV_ACT_FAILED);
        return;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.ra_id, sizeof(job.ra_id), remote->ra_id);
    job.now_ms = pav_now_ms();
    if (r->ab_resync || r->card_resync) {
        w->ab_resyncs++;
        w->card_resyncs++;
        job.clear_ab = 1;
        job.clear_card = 1;
        remote->force_ab_get = 1;
        remote->force_card_get = 1;
        if (pav_db_call(write_contact_job, &job) != 0) {
            publish_state(s, "error:server", "cannot store contacts", 0, PAV_ACT_FAILED);
            return;
        }
        begin_contacts(s, remote);
        return;
    }
    job.books = r->books;
    job.book_n = r->book_n;
    job.books_full = w->initial && w->phase == CONTACT_PHASE_HEAD && r->book_n >= 0 && r->query_ids != NULL ? 1 : 0;
    if (w->initial && w->phase == CONTACT_PHASE_HEAD && r->ab_state[0] != '\0') {
        job.books_full = 1;
    }
    job.cards = r->cards;
    job.card_n = r->card_n;
    job.ab_destroyed = r->ab_destroyed;
    job.ab_destroyed_n = r->ab_destroyed_n;
    job.card_destroyed = r->card_destroyed;
    job.card_destroyed_n = r->card_destroyed_n;
    if (w->phase == CONTACT_PHASE_HEAD && w->initial) {
        copy_fit(job.ab_state, sizeof(job.ab_state), r->ab_state);
    } else if (r->ab_state[0] != '\0' && !r->ab_more) {
        copy_fit(job.ab_state, sizeof(job.ab_state), r->ab_state);
        copy_fit(w->ab_state, sizeof(w->ab_state), r->ab_state);
    }
    if (r->card_state[0] != '\0' && (w->phase == CONTACT_PHASE_GET || !r->card_more)) {
        copy_fit(w->card_state, sizeof(w->card_state), r->card_state);
    }
    if (pav_db_call(write_contact_job, &job) != 0 || job.missing) {
        publish_state(s, "error:server", job.missing ? "request rejected" : "cannot store contacts", 0, PAV_ACT_FAILED);
        return;
    }
    if (job.changed) {
        w->changed = 1;
    }
    if (w->phase == CONTACT_PHASE_HEAD && w->initial) {
        free(w->fetch);
        w->fetch = r->query_ids;
        w->fetch_n = r->query_n;
        r->query_ids = NULL;
        r->query_n = 0;
        if (r->query_total >= 0) {
            w->card_total = r->query_total;
        }
        for (i = 0; i < w->fetch_n; i++) {
            if (contact_note_id(&w->seen, &w->seen_n, w->fetch[i].id) != 0) {
                w->seen_lost = 1;
            }
        }
        w->card_pos += w->fetch_n;
        if (w->fetch_n > 0) {
            w->phase = CONTACT_PHASE_GET;
            start_contacts_request(s, remote);
            return;
        }
    } else if (w->phase == CONTACT_PHASE_GET) {
        int more = w->initial && w->card_total >= 0 && w->card_pos < w->card_total;

        if (more) {
            w->phase = CONTACT_PHASE_HEAD;
            start_contacts_request(s, remote);
            return;
        }
        if (!w->initial && (r->ab_more || r->card_more)) {
            w->phase = CONTACT_PHASE_HEAD;
            start_contacts_request(s, remote);
            return;
        }
    } else if (!w->initial && w->phase == CONTACT_PHASE_HEAD) {
        free(w->fetch);
        w->fetch = r->card_fetch;
        w->fetch_n = r->card_fetch_n;
        r->card_fetch = NULL;
        r->card_fetch_n = 0;
        free(w->ab_fetch);
        w->ab_fetch = r->ab_fetch;
        w->ab_fetch_n = r->ab_fetch_n;
        r->ab_fetch = NULL;
        r->ab_fetch_n = 0;
        if (w->fetch_n > 0 || w->ab_fetch_n > 0) {
            if (r->ab_more || r->card_more) {
                w->phase = CONTACT_PHASE_HEAD;
                start_contacts_request(s, remote);
                return;
            }
            w->phase = CONTACT_PHASE_GET;
            start_contacts_request(s, remote);
            return;
        }
        if (r->ab_more || r->card_more) {
            w->phase = CONTACT_PHASE_HEAD;
            start_contacts_request(s, remote);
            return;
        }
    }
    if (w->initial && !w->seen_lost) {
        memset(&job, 0, sizeof(job));
        copy_fit(job.ra_id, sizeof(job.ra_id), remote->ra_id);
        job.now_ms = pav_now_ms();
        job.prune_cards = 1;
        job.keep = w->seen;
        job.keep_n = w->seen_n;
        copy_fit(job.card_state, sizeof(job.card_state), w->card_state);
        copy_fit(job.ab_state, sizeof(job.ab_state), w->ab_state[0] != '\0' ? w->ab_state : r->ab_state);
        if (pav_db_call(write_contact_job, &job) != 0) {
            publish_state(s, "error:server", "cannot store contacts", 0, PAV_ACT_FAILED);
            return;
        }
        if (job.changed) {
            w->changed = 1;
        }
    } else if (!w->initial) {
        memset(&job, 0, sizeof(job));
        copy_fit(job.ra_id, sizeof(job.ra_id), remote->ra_id);
        job.now_ms = pav_now_ms();
        copy_fit(job.card_state, sizeof(job.card_state), w->card_state);
        copy_fit(job.ab_state, sizeof(job.ab_state), w->ab_state);
        if (pav_db_call(write_contact_job, &job) != 0) {
            publish_state(s, "error:server", "cannot store contacts", 0, PAV_ACT_FAILED);
            return;
        }
    }
    if (contact_collect_photos(remote->ra_id, &w->photos, &w->photo_n) != 0) {
        pav_log("sync", PAV_WARN, 1, "cannot list contact photos for %s", s->account_id);
    }
    w->phase = CONTACT_PHASE_PHOTO;
    start_contacts_photo(s, remote);
}

static int split_composite(const char *id, char *ra, size_t ra_n, char *server, size_t server_n) {
    const char *slash;

    if (id == NULL || id[0] == '\0') {
        return -1;
    }
    slash = strrchr(id, '/');
    if (slash == NULL || slash == id || slash[1] == '\0') {
        return -1;
    }
    if ((size_t)(slash - id) >= ra_n || strlen(slash + 1) >= server_n) {
        return -1;
    }
    memcpy(ra, id, (size_t)(slash - id));
    ra[slash - id] = '\0';
    copy_fit(server, server_n, slash + 1);
    return 0;
}

static int contact_letter_ok(const char *letter) {
    if (letter == NULL) {
        return 1;
    }
    if (strcmp(letter, "0-9") == 0) {
        return 1;
    }
    return letter[0] >= 'A' && letter[0] <= 'Z' && letter[1] == '\0';
}

int pav_cmd_addressbook_list(json_t *args, json_t **data, PavError *err) {
    const char *filter = NULL;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *rows;
    json_t *root;
    int rc;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (list_account_arg(args, &filter, err) != 0 || !list_ready(err)) {
        return -1;
    }
    rows = json_array();
    root = json_object();
    if (rows == NULL || root == NULL || put_json(root, "books", rows) != 0) {
        json_decref(rows);
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        json_decref(root);
        pav_error_set(err, "internal", "cannot read address books", 0);
        return -1;
    }
    rc = sqlite3_prepare_v2(pav_db_read_handle(read),
                            "SELECT r.account_id, a.ra_id, a.id, a.name, a.is_default, a.my_rights, a.keywords "
                            "FROM addressbook a JOIN remote_account r ON r.id = a.ra_id "
                            "ORDER BY a.ra_id, a.name, a.id",
                            -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pav_db_read_end(read);
        json_decref(root);
        pav_error_set(err, "internal", "cannot read address books", 0);
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *account_id = (const char *)sqlite3_column_text(stmt, 0);
        const char *ra_id = (const char *)sqlite3_column_text(stmt, 1);
        const char *id = (const char *)sqlite3_column_text(stmt, 2);
        const char *name = (const char *)sqlite3_column_text(stmt, 3);
        const char *rights = sqlite3_column_type(stmt, 5) == SQLITE_NULL ? NULL : (const char *)sqlite3_column_text(stmt, 5);
        json_t *obj;
        json_t *rights_json;
        char composite[384];
        int wrote;

        if (account_id == NULL || ra_id == NULL || id == NULL) {
            continue;
        }
        if (filter != NULL && strcmp(filter, account_id) != 0) {
            continue;
        }
        wrote = snprintf(composite, sizeof(composite), "%s/%s", ra_id, id);
        obj = json_object();
        rights_json = parse_or_null(rights);
        {
            json_t *marks = pav_marks_array(sqlite3_column_text(stmt, 6) != NULL
                                                ? (const char *)sqlite3_column_text(stmt, 6)
                                                : "{}");

            if (wrote < 0 || (size_t)wrote >= sizeof(composite) || obj == NULL || rights_json == NULL || marks == NULL ||
                put_text(obj, "id", composite) != 0 || put_text(obj, "raId", ra_id) != 0 ||
                put_text(obj, "accountId", account_id) != 0 || put_text(obj, "name", name != NULL ? name : "") != 0 ||
                put_json(obj, "isDefault", json_boolean(sqlite3_column_int(stmt, 4) ? 1 : 0)) != 0 ||
                put_json(obj, "myRights", rights_json) != 0 || put_json(obj, "marks", marks) != 0 ||
                json_array_append_new(rows, obj) != 0) {
                json_decref(marks);
                json_decref(rights_json);
                json_decref(obj);
                sqlite3_finalize(stmt);
                pav_db_read_end(read);
                json_decref(root);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

int pav_cmd_contact_get(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    char ra[256];
    char server[128];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *root;
    json_t *card;
    int rc;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "id must be a non-empty string", 0);
                return -1;
            }
            id = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id == NULL || split_composite(id, ra, sizeof(ra), server, sizeof(server)) != 0) {
        pav_error_set(err, "bad_args", "id must be <raId>/<contactId>", 0);
        return -1;
    }
    if (!list_ready(err)) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read contact", 0);
        return -1;
    }
    rc = sqlite3_prepare_v2(pav_db_read_handle(read),
                            "SELECT r.account_id, c.ra_id, c.card_json, c.allow_remote, c.created, c.updated, c.keywords "
                            "FROM contact c JOIN remote_account r ON r.id = c.ra_id WHERE c.ra_id = ? AND c.id = ?",
                            -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read contact", 0);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, server, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        pav_error_set(err, "not_found", "contact not found", 0);
        return -1;
    }
    root = json_object();
    card = parse_or_null((const char *)sqlite3_column_text(stmt, 2));
    {
        json_t *marks = pav_marks_array(sqlite3_column_text(stmt, 6) != NULL ? (const char *)sqlite3_column_text(stmt, 6)
                                                                            : "{}");

        if (root == NULL || card == NULL || marks == NULL || put_text(root, "id", id) != 0 ||
            put_text(root, "raId", (const char *)sqlite3_column_text(stmt, 1)) != 0 ||
            put_text(root, "accountId", (const char *)sqlite3_column_text(stmt, 0)) != 0 ||
            put_json(root, "card", card) != 0 ||
            put_json(root, "allowRemote", json_boolean(sqlite3_column_int(stmt, 3) ? 1 : 0)) != 0 ||
            put_json(root, "created", json_integer(sqlite3_column_int64(stmt, 4))) != 0 ||
            put_json(root, "updated", json_integer(sqlite3_column_int64(stmt, 5))) != 0 ||
            put_json(root, "marks", marks) != 0) {
            json_decref(marks);
            json_decref(card);
            json_decref(root);
            sqlite3_finalize(stmt);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

static char *fts_quote(const char *query) {
    size_t n;
    size_t i;
    size_t o = 0;
    char *out;

    if (query == NULL) {
        return NULL;
    }
    n = strlen(query);
    out = malloc(n * 2 + 3);
    if (out == NULL) {
        return NULL;
    }
    out[o++] = '"';
    for (i = 0; i < n; i++) {
        if (query[i] == '"') {
            out[o++] = '"';
        }
        out[o++] = query[i];
    }
    out[o++] = '"';
    out[o] = '\0';
    return out;
}

int pav_cmd_contact_list(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *book_id = NULL;
    const char *smart_id = NULL;
    const char *letter = NULL;
    const char *query = NULL;
    int have_offset = 0;
    int have_limit = 0;
    int offset = 0;
    int limit = 0;
    char book_ra[256];
    char book_server[128];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *rows;
    json_t *root;
    char *quoted = NULL;
    char *stored = NULL;
    int64_t cutoff;
    int total = 0;
    int skipped = 0;
    int rc;
    const char *sql;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "bookId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "bookId must be a non-empty string", 0);
                return -1;
            }
            book_id = json_string_value(value);
        } else if (strcmp(key, "smartId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "smartId must be a non-empty string", 0);
                return -1;
            }
            smart_id = json_string_value(value);
        } else if (strcmp(key, "letter") == 0) {
            if (!json_is_string(value) || !contact_letter_ok(json_string_value(value))) {
                pav_error_set(err, "bad_args", "letter must be A-Z or 0-9", 0);
                return -1;
            }
            letter = json_string_value(value);
        } else if (strcmp(key, "query") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "query must be a string", 0);
                return -1;
            }
            query = json_string_value(value);
        } else if (strcmp(key, "offset") == 0) {
            if (!json_is_integer(value) || json_integer_value(value) < 0) {
                pav_error_set(err, "bad_args", "offset must be an integer >= 0", 0);
                return -1;
            }
            offset = (int)json_integer_value(value);
            have_offset = 1;
        } else if (strcmp(key, "limit") == 0) {
            if (!json_is_integer(value) || json_integer_value(value) < 1 || json_integer_value(value) > 10000) {
                pav_error_set(err, "bad_args", "limit must be an integer from 1 to 10000", 0);
                return -1;
            }
            limit = (int)json_integer_value(value);
            have_limit = 1;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (!have_offset || !have_limit) {
        pav_error_set(err, "bad_args", "offset and limit are required", 0);
        return -1;
    }
    if (book_id != NULL && split_composite(book_id, book_ra, sizeof(book_ra), book_server, sizeof(book_server)) != 0) {
        pav_error_set(err, "bad_args", "bookId must be <raId>/<bookId>", 0);
        return -1;
    }
    if (!list_ready(err)) {
        return -1;
    }
    if (smart_id != NULL) {
        if (pav_db_read_begin(&read) != 0) {
            pav_error_set(err, "internal", "cannot read contacts", 0);
            return -1;
        }
        if (pav_contactsmart_query(pav_db_read_handle(read), smart_id, &stored, err) != 0) {
            pav_db_read_end(read);
            return -1;
        }
        pav_db_read_end(read);
        read = NULL;
        if (stored != NULL && (query == NULL || query[0] == '\0')) {
            query = stored;
        }
    }
    if (query != NULL && query[0] != '\0') {
        quoted = fts_quote(query);
        if (quoted == NULL) {
            free(stored);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    cutoff = pav_now_ms() - CONTACT_RECENT_MS;
    rows = json_array();
    root = json_object();
    if (rows == NULL || root == NULL || put_json(root, "contacts", rows) != 0) {
        json_decref(rows);
        json_decref(root);
        free(quoted);
        free(stored);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        json_decref(root);
        free(quoted);
        free(stored);
        pav_error_set(err, "internal", "cannot read contacts", 0);
        return -1;
    }
    sql = quoted != NULL
              ? "SELECT r.account_id, c.ra_id, c.id, c.full_name, c.sort_name, c.emails_json, c.card_json, "
                "c.allow_remote, c.created, c.updated, c.book_ids, c.keywords FROM contact c "
                "JOIN remote_account r ON r.id = c.ra_id JOIN contact_fts f ON f.rowid = c.rowid "
                "WHERE contact_fts MATCH ? ORDER BY c.sort_name, c.full_name, c.id"
              : "SELECT r.account_id, c.ra_id, c.id, c.full_name, c.sort_name, c.emails_json, c.card_json, "
                "c.allow_remote, c.created, c.updated, c.book_ids, c.keywords FROM contact c "
                "JOIN remote_account r ON r.id = c.ra_id ORDER BY c.sort_name, c.full_name, c.id";
    if (sqlite3_prepare_v2(pav_db_read_handle(read), sql, -1, &stmt, NULL) != SQLITE_OK) {
        pav_db_read_end(read);
        json_decref(root);
        free(quoted);
        free(stored);
        pav_error_set(err, "internal", "cannot read contacts", 0);
        return -1;
    }
    if (quoted != NULL) {
        sqlite3_bind_text(stmt, 1, quoted, -1, SQLITE_TRANSIENT);
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *account_id = (const char *)sqlite3_column_text(stmt, 0);
        const char *ra_id = (const char *)sqlite3_column_text(stmt, 1);
        const char *id = (const char *)sqlite3_column_text(stmt, 2);
        const char *full = (const char *)sqlite3_column_text(stmt, 3);
        const char *sort = (const char *)sqlite3_column_text(stmt, 4);
        const char *emails = (const char *)sqlite3_column_text(stmt, 5);
        const char *card_text = (const char *)sqlite3_column_text(stmt, 6);
        const char *books = (const char *)sqlite3_column_text(stmt, 10);
        int64_t created = sqlite3_column_int64(stmt, 8);
        int64_t updated = sqlite3_column_int64(stmt, 9);
        json_t *card = card_text != NULL ? json_loads(card_text, 0, NULL) : NULL;
        json_t *obj;
        json_t *emails_json;
        json_t *books_json;
        char composite[384];
        char org[256];
        char phone[128];
        char primary[320];
        char first;
        int wrote;
        int keep = 1;

        org[0] = '\0';
        phone[0] = '\0';
        primary[0] = '\0';
        if (json_is_object(card)) {
            json_t *omaps = json_object_get(card, "organizations");
            json_t *phones = json_object_get(card, "phones");
            const char *okey;
            json_t *oval;

            if (json_is_object(omaps)) {
                json_object_foreach(omaps, okey, oval) {
                    const char *nm = json_string_value(json_object_get(oval, "name"));

                    (void)okey;
                    if (nm != NULL) {
                        copy_fit(org, sizeof(org), nm);
                        break;
                    }
                }
            }
            if (json_is_object(phones)) {
                json_object_foreach(phones, okey, oval) {
                    const char *nm = json_string_value(json_object_get(oval, "number"));

                    (void)okey;
                    if (nm != NULL) {
                        copy_fit(phone, sizeof(phone), nm);
                        break;
                    }
                }
            }
        }
        contact_primary_email(card, NULL, primary, sizeof(primary));
        if (primary[0] == '\0') {
            json_t *listed = parse_or_null(emails);

            contact_primary_email(NULL, listed, primary, sizeof(primary));
            json_decref(listed);
        }
        json_decref(card);
        card = NULL;
        if (book_id != NULL) {
            json_t *arr = books != NULL ? json_loads(books, 0, NULL) : NULL;
            size_t bi;
            int hit = 0;

            if (ra_id == NULL || strcmp(ra_id, book_ra) != 0) {
                hit = 0;
            } else if (json_is_array(arr)) {
                for (bi = 0; bi < json_array_size(arr); bi++) {
                    const char *one = json_string_value(json_array_get(arr, bi));

                    if (one != NULL && strcmp(one, book_server) == 0) {
                        hit = 1;
                        break;
                    }
                }
            }
            json_decref(arr);
            if (!hit) {
                keep = 0;
            }
        }
        if (keep && smart_id != NULL) {
            int smart_keep = 0;

            if (pav_contactsmart_keep(pav_db_read_handle(read), smart_id, ra_id, id, books, created, updated, cutoff,
                                      &smart_keep, err) != 0) {
                json_decref(card);
                sqlite3_finalize(stmt);
                pav_db_read_end(read);
                json_decref(root);
                free(quoted);
                free(stored);
                return -1;
            }
            if (!smart_keep) {
                keep = 0;
            }
        }
        if (keep && letter != NULL) {
            first = sort != NULL && sort[0] != '\0' ? sort[0] : (full != NULL ? full[0] : '\0');
            if (first >= 'a' && first <= 'z') {
                first = (char)(first - 'a' + 'A');
            }
            if (strcmp(letter, "0-9") == 0) {
                if (first >= 'A' && first <= 'Z') {
                    keep = 0;
                }
            } else if (first != letter[0]) {
                keep = 0;
            }
        }
        if (!keep || account_id == NULL || ra_id == NULL || id == NULL) {
            continue;
        }
        total++;
        if (skipped < offset) {
            skipped++;
            continue;
        }
        if (json_array_size(rows) >= (size_t)limit) {
            continue;
        }
        wrote = snprintf(composite, sizeof(composite), "%s/%s", ra_id, id);
        obj = json_object();
        emails_json = parse_or_null(emails);
        books_json = parse_or_null(books);
        {
            json_t *marks = pav_marks_array(sqlite3_column_text(stmt, 11) != NULL
                                                ? (const char *)sqlite3_column_text(stmt, 11)
                                                : "{}");

            if (wrote < 0 || (size_t)wrote >= sizeof(composite) || obj == NULL || emails_json == NULL ||
                books_json == NULL || marks == NULL || put_text(obj, "id", composite) != 0 ||
                put_text(obj, "raId", ra_id) != 0 || put_text(obj, "accountId", account_id) != 0 ||
                put_text(obj, "fullName", full != NULL ? full : "") != 0 ||
                put_text(obj, "sortName", sort != NULL ? sort : "") != 0 || put_json(obj, "emails", emails_json) != 0 ||
                put_json(obj, "bookIds", books_json) != 0 || put_text(obj, "organization", org) != 0 ||
                put_text(obj, "phone", phone) != 0 ||
                put_json(obj, "allowRemote", json_boolean(sqlite3_column_int(stmt, 7) ? 1 : 0)) != 0 ||
                put_json(obj, "created", json_integer(created)) != 0 ||
                put_json(obj, "updated", json_integer(updated)) != 0 || put_json(obj, "marks", marks) != 0 ||
                put_text(obj, "primaryEmail", primary) != 0 ||
                json_array_append_new(rows, obj) != 0) {
                json_decref(marks);
                json_decref(emails_json);
                json_decref(books_json);
                json_decref(obj);
                sqlite3_finalize(stmt);
                pav_db_read_end(read);
                json_decref(root);
                free(quoted);
                free(stored);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    free(quoted);
    free(stored);
    if (put_int_field(root, "total", total) != 0) {
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *data = root;
    return 0;
}

static int contact_known_key(const char *key) {
    static const char *known[] = {
        "@type",          "version",     "uid",           "kind",         "language",
        "prodId",         "created",     "updated",       "name",         "nicknames",
        "emails",         "phones",      "addresses",     "organizations","titles",
        "notes",          "anniversaries","photos",       "onlineServices","addressBookIds",
        "speakToAs",      "relatedTo",   "personalInfo",  "calendars",    "schedulingAddresses",
        "cryptoKeys",     "directories", "links",         "preferredLanguages", "media",
        "localizations",  "id",          NULL};
    int i;

    if (key == NULL) {
        return 0;
    }
    for (i = 0; known[i] != NULL; i++) {
        if (strcmp(key, known[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int contact_merge_unknown(json_t *card, const char *old_json) {
    json_t *old;
    const char *key;
    json_t *val;

    if (!json_is_object(card) || old_json == NULL) {
        return 0;
    }
    old = json_loads(old_json, 0, NULL);
    if (!json_is_object(old)) {
        json_decref(old);
        return 0;
    }
    json_object_foreach(old, key, val) {
        if (!contact_known_key(key) && json_object_get(card, key) == NULL) {
            if (json_object_set(card, key, val) != 0) {
                json_decref(old);
                return -1;
            }
        }
    }
    json_decref(old);
    return 0;
}

static int contact_store_card(sqlite3 *db, const char *ra_id, const char *id, json_t *card, int allow_remote,
                              const char *keywords, int64_t created, int64_t updated) {
    char *full = NULL;
    char *emails_txt = NULL;
    char *org = NULL;
    char *notes = NULL;
    char *sort = NULL;
    char *books = NULL;
    char *emails = NULL;
    char *card_json = NULL;
    const char *uid;
    int64_t old_row = 0;
    char *old_full = NULL;
    char *old_emails = NULL;
    char *old_org = NULL;
    char *old_notes = NULL;
    char *old_card = NULL;
    sqlite3_stmt *stmt = NULL;
    int had;

    if (!json_is_object(card) || contact_fts_text(card, &full, &emails_txt, &org, &notes) != 0) {
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        return -1;
    }
    sort = contact_sort_name(card, full);
    books = contact_book_ids(card);
    emails = contact_emails_json(card);
    card_json = json_dumps(card, JSON_COMPACT);
    uid = json_string_value(json_object_get(card, "uid"));
    had = contact_old_fts(db, ra_id, id, &old_row, &old_full, &old_emails, &old_org, &old_notes, &old_card);
    if (had < 0 || sort == NULL || books == NULL || emails == NULL || card_json == NULL) {
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        free(sort);
        free(books);
        free(emails);
        free(card_json);
        free(old_full);
        free(old_emails);
        free(old_org);
        free(old_notes);
        free(old_card);
        return -1;
    }
    if (had && contact_fts_delete_row(db, old_row, old_full, old_emails, old_org, old_notes) != 0) {
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        free(sort);
        free(books);
        free(emails);
        free(card_json);
        free(old_full);
        free(old_emails);
        free(old_org);
        free(old_notes);
        free(old_card);
        return -1;
    }
    if (pav_db_prepare(db, "op.card_upsert",
                       "INSERT INTO contact (ra_id, id, book_ids, uid, full_name, sort_name, emails_json, card_json, "
                       "allow_remote, created, updated, keywords) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                       "ON CONFLICT(ra_id, id) DO UPDATE SET book_ids = excluded.book_ids, uid = excluded.uid, "
                       "full_name = excluded.full_name, sort_name = excluded.sort_name, emails_json = excluded.emails_json, "
                       "card_json = excluded.card_json, created = excluded.created, updated = excluded.updated",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, id) != 0 ||
        pav_db_bind_text(stmt, 3, books) != 0 || pav_db_bind_text(stmt, 4, uid) != 0 ||
        pav_db_bind_text(stmt, 5, full) != 0 || pav_db_bind_text(stmt, 6, sort) != 0 ||
        pav_db_bind_text(stmt, 7, emails) != 0 || pav_db_bind_text(stmt, 8, card_json) != 0 ||
        pav_db_bind_int(stmt, 9, allow_remote ? 1 : 0) != 0 || pav_db_bind_int64(stmt, 10, created) != 0 ||
        pav_db_bind_int64(stmt, 11, updated) != 0 ||
        pav_db_bind_text(stmt, 12, keywords != NULL ? keywords : "{}") != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        free(sort);
        free(books);
        free(emails);
        free(card_json);
        free(old_full);
        free(old_emails);
        free(old_org);
        free(old_notes);
        free(old_card);
        return -1;
    }
    if (!had) {
        old_row = sqlite3_last_insert_rowid(db);
    }
    if (contact_fts_insert_row(db, old_row, full, emails_txt, org, notes) != 0) {
        free(full);
        free(emails_txt);
        free(org);
        free(notes);
        free(sort);
        free(books);
        free(emails);
        free(card_json);
        free(old_full);
        free(old_emails);
        free(old_org);
        free(old_notes);
        free(old_card);
        return -1;
    }
    free(full);
    free(emails_txt);
    free(org);
    free(notes);
    free(sort);
    free(books);
    free(emails);
    free(card_json);
    free(old_full);
    free(old_emails);
    free(old_org);
    free(old_notes);
    free(old_card);
    return 0;
}

int pav_contact_load_card(sqlite3 *db, const char *ra_id, const char *id, char **card_json) {
    sqlite3_stmt *stmt = NULL;
    const char *text;

    if (card_json == NULL) {
        return -1;
    }
    *card_json = NULL;
    if (sqlite3_prepare_v2(db, "SELECT card_json FROM contact WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 1;
    }
    text = (const char *)sqlite3_column_text(stmt, 0);
    *card_json = strdup(text != NULL ? text : "{}");
    sqlite3_finalize(stmt);
    return *card_json != NULL ? 0 : -1;
}

int pav_contact_write_row(sqlite3 *db, const char *ra_id, const char *id, json_t *card, int create, int64_t now_ms) {
    sqlite3_stmt *stmt = NULL;
    json_t *copy;
    char *old_json = NULL;
    int allow = 0;
    char *keywords = NULL;
    int64_t created = now_ms;
    int64_t updated = now_ms;
    int had;
    int rc;

    if (db == NULL || ra_id == NULL || id == NULL || !json_is_object(card)) {
        return -1;
    }
    copy = json_deep_copy(card);
    if (copy == NULL) {
        return -1;
    }
    json_object_del(copy, "id");
    had = pav_contact_load_card(db, ra_id, id, &old_json);
    if (had < 0) {
        json_decref(copy);
        return -1;
    }
    if (!create && had == 1) {
        json_decref(copy);
        free(old_json);
        return 1;
    }
    if (had == 0) {
        if (contact_merge_unknown(copy, old_json) != 0) {
            json_decref(copy);
            free(old_json);
            return -1;
        }
        if (sqlite3_prepare_v2(db,
                               "SELECT allow_remote, IFNULL(keywords, '{}'), created, updated FROM contact "
                               "WHERE ra_id = ? AND id = ?",
                               -1, &stmt, NULL) != SQLITE_OK) {
            json_decref(copy);
            free(old_json);
            return -1;
        }
        sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *kw = (const char *)sqlite3_column_text(stmt, 1);

            allow = sqlite3_column_int(stmt, 0) ? 1 : 0;
            keywords = strdup(kw != NULL ? kw : "{}");
            created = sqlite3_column_int64(stmt, 2);
            if (created <= 0) {
                created = now_ms;
            }
        }
        sqlite3_finalize(stmt);
    }
    rc = contact_store_card(db, ra_id, id, copy, allow, keywords != NULL ? keywords : "{}", created, updated);
    json_decref(copy);
    free(old_json);
    free(keywords);
    return rc;
}

int pav_contact_delete_row(sqlite3 *db, const char *ra_id, const char *id, char **card_json, int *allow_remote,
                           char **keywords, int64_t *created, int64_t *updated) {
    sqlite3_stmt *stmt = NULL;
    int64_t rowid = 0;
    char *full = NULL;
    char *emails = NULL;
    char *org = NULL;
    char *notes = NULL;
    char *old_card = NULL;
    int had;

    if (card_json != NULL) {
        *card_json = NULL;
    }
    if (keywords != NULL) {
        *keywords = NULL;
    }
    had = contact_old_fts(db, ra_id, id, &rowid, &full, &emails, &org, &notes, &old_card);
    if (had < 0) {
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(old_card);
        return -1;
    }
    if (had == 0) {
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(old_card);
        return 1;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT allow_remote, IFNULL(keywords, '{}'), created, updated FROM contact "
                           "WHERE ra_id = ? AND id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(old_card);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(old_card);
        return 1;
    }
    if (allow_remote != NULL) {
        *allow_remote = sqlite3_column_int(stmt, 0) ? 1 : 0;
    }
    if (keywords != NULL) {
        const char *kw = (const char *)sqlite3_column_text(stmt, 1);

        *keywords = strdup(kw != NULL ? kw : "{}");
    }
    if (created != NULL) {
        *created = sqlite3_column_int64(stmt, 2);
    }
    if (updated != NULL) {
        *updated = sqlite3_column_int64(stmt, 3);
    }
    sqlite3_finalize(stmt);
    if (contact_fts_delete_row(db, rowid, full, emails, org, notes) != 0 ||
        pav_db_prepare(db, "op.card_del", "DELETE FROM contact WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, id) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        free(full);
        free(emails);
        free(org);
        free(notes);
        free(old_card);
        if (keywords != NULL) {
            free(*keywords);
            *keywords = NULL;
        }
        return -1;
    }
    if (card_json != NULL) {
        *card_json = old_card;
        old_card = NULL;
    }
    free(full);
    free(emails);
    free(org);
    free(notes);
    free(old_card);
    return 0;
}

int pav_contact_restore_row(sqlite3 *db, const char *ra_id, const char *id, const char *card_json, int allow_remote,
                            const char *keywords, int64_t created, int64_t updated) {
    json_t *card = card_json != NULL ? json_loads(card_json, 0, NULL) : NULL;
    int rc;

    if (!json_is_object(card)) {
        json_decref(card);
        return -1;
    }
    rc = contact_store_card(db, ra_id, id, card, allow_remote, keywords, created, updated);
    json_decref(card);
    return rc;
}

int pav_contact_remap_id(sqlite3 *db, const char *ra_id, const char *from_id, const char *to_id) {
    sqlite3_stmt *stmt = NULL;

    if (from_id == NULL || to_id == NULL || strcmp(from_id, to_id) == 0) {
        return 0;
    }
    if (pav_db_prepare(db, "op.card_reid", "UPDATE contact SET id = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, to_id) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
        pav_db_bind_text(stmt, 3, from_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

int pav_contact_set_allow(sqlite3 *db, const char *ra_id, const char *id, int allow) {
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "op.card_allow", "UPDATE contact SET allow_remote = ? WHERE ra_id = ? AND id = ?", &stmt) !=
            0 ||
        pav_db_bind_int(stmt, 1, allow ? 1 : 0) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
        pav_db_bind_text(stmt, 3, id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return sqlite3_changes(db) > 0 ? 0 : 1;
}

typedef struct AllowWrite {
    char ra_id[256];
    char id[128];
    int allow;
    int missing;
} AllowWrite;

static int allow_write_job(void *ctx, sqlite3 *db) {
    AllowWrite *w = ctx;
    int rc = pav_contact_set_allow(db, w->ra_id, w->id, w->allow);

    if (rc == 1) {
        w->missing = 1;
        return 0;
    }
    return rc;
}

int pav_cmd_contact_allow_remote(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    int allow = -1;
    char ra[256];
    char server[128];
    AllowWrite job;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "id must be a non-empty string", 0);
                return -1;
            }
            id = json_string_value(value);
        } else if (strcmp(key, "allow") == 0) {
            if (!json_is_boolean(value)) {
                pav_error_set(err, "bad_args", "allow must be a boolean", 0);
                return -1;
            }
            allow = json_is_true(value) ? 1 : 0;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id == NULL || allow < 0 || split_composite(id, ra, sizeof(ra), server, sizeof(server)) != 0) {
        pav_error_set(err, "bad_args", "id must be <raId>/<contactId> and allow is required", 0);
        return -1;
    }
    if (!list_ready(err)) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.ra_id, sizeof(job.ra_id), ra);
    copy_fit(job.id, sizeof(job.id), server);
    job.allow = allow;
    if (pav_db_call(allow_write_job, &job) != 0) {
        pav_error_set(err, "internal", "cannot set allow_remote", 0);
        return -1;
    }
    if (job.missing) {
        pav_error_set(err, "not_found", "contact not found", 0);
        return -1;
    }
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}
