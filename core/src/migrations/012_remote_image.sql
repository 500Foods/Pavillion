CREATE TABLE remote_image (email_rowid INT NOT NULL REFERENCES email ON DELETE CASCADE, url TEXT NOT NULL,
  blob_id TEXT NOT NULL, name TEXT, mime TEXT, size INT, PRIMARY KEY (email_rowid, url));
