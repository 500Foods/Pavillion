CREATE TABLE signature (id TEXT PRIMARY KEY, name TEXT NOT NULL, html TEXT, text TEXT, updated INT);
CREATE TABLE signature_part (signature_id TEXT NOT NULL REFERENCES signature ON DELETE CASCADE,
  cid TEXT NOT NULL, blob_id TEXT NOT NULL, name TEXT, mime TEXT, size INT,
  PRIMARY KEY (signature_id, cid));
ALTER TABLE identity ADD COLUMN signature_id TEXT;
