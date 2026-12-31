-- State database layout immediately before slice 06 (no spoken_history table).
CREATE TABLE pending (
    receipt_id INTEGER PRIMARY KEY AUTOINCREMENT,
    received_ns INTEGER NOT NULL,
    body TEXT NOT NULL,
    source TEXT,
    item_key TEXT
);
INSERT INTO pending(receipt_id, received_ns, body, source, item_key)
VALUES (41, 110000000000, 'legacy synthetic first', NULL, NULL);
INSERT INTO pending(receipt_id, received_ns, body, source, item_key)
VALUES (77, 220000000000, 'legacy synthetic second', NULL, NULL);
