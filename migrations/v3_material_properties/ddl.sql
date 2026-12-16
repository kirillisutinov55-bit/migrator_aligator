CREATE INDEX ix_materials_symmetry ON materials(symmetries_name);

ALTER TABLE properties ADD COLUMN display_order INTEGER NOT NULL DEFAULT 0;
