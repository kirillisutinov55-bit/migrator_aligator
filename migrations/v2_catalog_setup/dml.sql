UPDATE materials SET source = 'catalog' WHERE id = (SELECT min(id) FROM materials);

INSERT INTO catalog_labels VALUES ('draft', 'Draft');

INSERT INTO catalog_labels VALUES ('review', 'Review');

INSERT INTO catalog_labels VALUES ('ready', 'Ready');

UPDATE catalog_labels SET label = 'Work in progress' WHERE code = 'draft';
