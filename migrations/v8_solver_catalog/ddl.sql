ALTER TABLE solvers ADD COLUMN notes TEXT;

CREATE INDEX ix_catalog_labels_rank ON catalog_labels(rank, code);
