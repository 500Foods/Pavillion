CREATE TABLE watchdog (
  id INTEGER PRIMARY KEY,
  session INTEGER NOT NULL,
  started INTEGER NOT NULL,
  ended INTEGER,
  duration_ms INTEGER,
  side TEXT NOT NULL,
  name TEXT NOT NULL,
  js_op TEXT NOT NULL,
  js_age_ms INTEGER,
  host_age_ms INTEGER,
  webkit_responsive INTEGER NOT NULL,
  core_rss_kb INTEGER,
  children_rss_kb INTEGER,
  child_count INTEGER
);
CREATE INDEX watchdog_started ON watchdog (started);
