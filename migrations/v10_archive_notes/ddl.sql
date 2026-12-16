CREATE VIEW catalog_label_details AS
SELECT labels.code, labels.label, labels.rank, notes.note
FROM catalog_labels AS labels
LEFT JOIN catalog_label_notes AS notes ON notes.code = labels.code;
