CREATE TABLE symmetries
(
    name text PRIMARY KEY,
    user_name text,
    description text
);

CREATE TABLE materials
(
    id text PRIMARY KEY,
    symmetries_name text REFERENCES symmetries(name) ON DELETE CASCADE ON UPDATE CASCADE,
    description text
);

CREATE TABLE models_classification_tree(
    child INTEGER PRIMARY KEY AUTOINCREMENT,
    parent INTEGER REFERENCES models_classification_tree (child) ON DELETE CASCADE,
    name varchar NOT NULL
);

CREATE TABLE models
(
    name text PRIMARY KEY,
    user_name text UNIQUE DEFAULT name,
    branch integer REFERENCES models_classification_tree (child) ON DELETE CASCADE ON UPDATE CASCADE,
    description text
);

CREATE TABLE submodels
(
    model_name text REFERENCES models (name) ON DELETE CASCADE ON UPDATE CASCADE,
    submodel_name text REFERENCES models (name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(model_name, submodel_name)
);

CREATE TABLE properties
(
    name text PRIMARY KEY,
    user_name text,
    unit text,
    description text
);

CREATE TABLE symmetryComposition
(
    symmetry_name text REFERENCES symmetries(name) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(symmetry_name, properties_name)
);

CREATE TABLE modelComposition
(
    models_name text REFERENCES models (name) ON DELETE CASCADE  ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(models_name, properties_name)
);

CREATE TABLE propertiesSet
(
    materials_name text REFERENCES materials (id) ON DELETE CASCADE ON UPDATE CASCADE,
    models_name text REFERENCES models (name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(materials_name,models_name)
);

CREATE TABLE propertyValueScalar
(
    materials_name text NOT NULL REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    minValue float NOT NULL,
    maxValue float,
    steps int DEFAULT 1,
    PRIMARY KEY(materials_name, properties_name),
    CHECK (((steps > 1) AND (maxValue IS NOT NULL)) OR (steps = 1))
);

CREATE TABLE materialChildren
(
    child_materials_name text NOT NULL REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    parent_materials_name text REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    childRoles_id int NOT NULL,
    models_name text REFERENCES models(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY (parent_materials_name, childRoles_id),
    UNIQUE (parent_materials_name, childRoles_id, models_name)
);

CREATE TABLE approximations
(
    name text,
    description text NOT NULL,
    PRIMARY KEY(name)
);

CREATE TABLE properties_approximations
(
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    approximations_name text REFERENCES approximations(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(approximations_name, properties_name)
);

CREATE TABLE propertiesDirections
(
    materials_name text REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    approximations_name text REFERENCES approximations(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(materials_name, properties_name)
);

CREATE TABLE directionParameters
(
    materials_name text REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    orderIndex int NOT NULL,
    arg_childRole_id int,
    argName text NOT NULL DEFAULT 'неизвестно',
    steps int NOT NULL,
    degree int NOT NULL,
    minValue float NOT NULL,
    maxValue float NOT NULL,
    PRIMARY KEY(materials_name, properties_name, orderIndex),
    FOREIGN KEY (materials_name, arg_childRole_id) REFERENCES materialChildren(parent_materials_name, childRoles_id)
    ON DELETE CASCADE ON UPDATE CASCADE,
    FOREIGN KEY (materials_name, properties_name)  REFERENCES propertiesDirections(materials_name, properties_name)
    ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE TABLE nodes
(
    materials_name text REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    orderIndex int NOT NULL,
    value float NOT NULL,
    PRIMARY KEY(materials_name, properties_name, orderIndex),
    FOREIGN KEY (materials_name, properties_name) REFERENCES propertiesDirections(materials_name, properties_name)
    ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE TABLE coefficients
(
    materials_name text REFERENCES materials(id) ON DELETE CASCADE ON UPDATE CASCADE,
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    orderIndex int NOT NULL,
    value float NOT NULL,
    weight float DEFAULT 1.0,
    PRIMARY KEY(materials_name, properties_name, orderIndex),
    FOREIGN KEY (materials_name, properties_name) REFERENCES propertiesDirections(materials_name, properties_name) ON DELETE CASCADE
);

CREATE TABLE specialCoefficients
(
    properties_name text REFERENCES properties(name) ON DELETE CASCADE ON UPDATE CASCADE,
    approximations_name text REFERENCES approximations(name) ON DELETE CASCADE ON UPDATE CASCADE,
    orderIndex int,
    key text not null,
    PRIMARY KEY(properties_name, approximations_name, orderIndex)
);

CREATE TABLE solvers
(
    name varchar PRIMARY KEY,
    description varchar
);

CREATE TABLE solverComposition
(
    solvers_name text REFERENCES solvers (name) ON DELETE CASCADE ON UPDATE CASCADE,
    models_name text REFERENCES models(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(models_name, solvers_name)
);

CREATE TABLE solverCompositeComposition
(
    solvers_name text REFERENCES solvers (name) ON DELETE CASCADE ON UPDATE CASCADE,
    models_name text REFERENCES models(name) ON DELETE CASCADE ON UPDATE CASCADE,
    PRIMARY KEY(models_name, solvers_name)
);

CREATE TABLE model_symmetries(
models_name text REFERENCES models(name) ON DELETE CASCADE ON UPDATE CASCADE,
symmetries_name text REFERENCES symmetries(name) ON DELETE CASCADE ON UPDATE CASCADE,
PRIMARY KEY (models_name,symmetries_name));
