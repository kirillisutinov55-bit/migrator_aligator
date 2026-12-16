ALTER TABLE materials ADD COLUMN source TEXT;

CREATE INDEX ix_models_branch ON models(branch);

CREATE TABLE catalog_labels (code TEXT PRIMARY KEY, label TEXT NOT NULL);
