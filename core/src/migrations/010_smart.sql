CREATE TABLE smart_folder (
  id TEXT PRIMARY KEY,
  parent_id TEXT REFERENCES smart_folder(id) ON DELETE CASCADE,
  name TEXT NOT NULL,
  sort_order INT NOT NULL,
  badge TEXT NOT NULL DEFAULT 'unread',
  match_role TEXT,
  match_name TEXT,
  starter INT NOT NULL DEFAULT 0
);
CREATE TABLE smart_folder_member (
  folder_id TEXT NOT NULL REFERENCES smart_folder(id) ON DELETE CASCADE,
  ra_id TEXT NOT NULL,
  mailbox_id TEXT NOT NULL,
  included INT NOT NULL,
  PRIMARY KEY (folder_id, ra_id, mailbox_id)
);
INSERT INTO smart_folder (id, parent_id, name, sort_order, badge, match_role, match_name, starter) VALUES
  ('sf:inbox', NULL, 'Inbox', 0, 'unread', 'inbox', NULL, 1),
  ('sf:drafts', NULL, 'Drafts', 1, 'unread', 'drafts', NULL, 1),
  ('sf:sent', NULL, 'Sent', 2, 'unread', 'sent', NULL, 1),
  ('sf:archive', NULL, 'Archive', 3, 'unread', 'archive', NULL, 1),
  ('sf:junk', NULL, 'Junk', 4, 'unread', 'junk', NULL, 1),
  ('sf:trash', NULL, 'Trash', 5, 'unread', 'trash', NULL, 1),
  ('sf:templates', NULL, 'Templates', 6, 'unread', NULL, 'Templates', 1);
