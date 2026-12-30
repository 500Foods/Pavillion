CREATE TABLE addressbook (ra_id TEXT, id TEXT, name TEXT, is_default INT, my_rights TEXT, PRIMARY KEY (ra_id, id));
CREATE TABLE contact (rowid INTEGER PRIMARY KEY, ra_id TEXT, id TEXT, book_ids TEXT, uid TEXT,
  full_name TEXT, sort_name TEXT, emails_json TEXT, card_json TEXT, allow_remote INT NOT NULL DEFAULT 0,
  created INT, updated INT, UNIQUE (ra_id, id));
CREATE VIRTUAL TABLE contact_fts USING fts5(full_name, emails, org, notes, content='');
CREATE TABLE contact_smart (id TEXT PRIMARY KEY, name TEXT NOT NULL, kind TEXT NOT NULL,
  match_kind TEXT, query TEXT, icon TEXT, badge TEXT, sort INT NOT NULL);
CREATE TABLE contact_smart_member (smart_id TEXT NOT NULL REFERENCES contact_smart(id) ON DELETE CASCADE,
  ra_id TEXT NOT NULL, book_id TEXT NOT NULL, included INT NOT NULL,
  PRIMARY KEY (smart_id, ra_id, book_id));
DROP TABLE remote_allow;
INSERT INTO contact_smart (id, name, kind, match_kind, query, icon, badge, sort) VALUES
  ('cs:all', 'All Contacts', 'starter', 'all', NULL, NULL, 'total', 0),
  ('cs:recent-added', 'Recently added', 'starter', 'recent_added', NULL, NULL, 'total', 1),
  ('cs:recent-modified', 'Recently modified', 'starter', 'recent_modified', NULL, NULL, 'total', 2);
