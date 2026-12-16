INSERT INTO catalog_label_notes (code, note)
SELECT code, 'Retained for reference.' FROM catalog_labels WHERE code = 'archive';
