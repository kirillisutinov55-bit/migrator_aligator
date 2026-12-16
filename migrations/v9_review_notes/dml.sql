INSERT INTO catalog_label_notes (code, note)
SELECT code, 'Review is required before publication.' FROM catalog_labels WHERE code = 'review';

INSERT INTO catalog_label_notes (code, note)
SELECT code, 'Ready for publication.' FROM catalog_labels WHERE code = 'ready';
