INSERT INTO contact_smart (id, name, kind, match_kind, query, icon, badge, sort, keywords, parent_id)
SELECT 'cs:trusted', 'Trusted Senders', 'starter', 'trusted', NULL, NULL, 'total', 3, '{}', NULL
WHERE NOT EXISTS (SELECT 1 FROM contact_smart WHERE id = 'cs:trusted');
