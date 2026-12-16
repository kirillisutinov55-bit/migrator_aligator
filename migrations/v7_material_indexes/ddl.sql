CREATE VIEW materials_overview AS SELECT id, symmetries_name, source FROM materials;

CREATE INDEX ix_classification_parent ON models_classification_tree(parent);
