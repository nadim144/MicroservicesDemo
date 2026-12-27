CREATE SEQUENCE IF NOT EXISTS order_id_seq START 1001;

CREATE TABLE IF NOT EXISTS orders (
    order_id TEXT PRIMARY KEY,
    status TEXT NOT NULL,
    item TEXT NOT NULL,
    quantity_ordered INT NOT NULL
);

CREATE TABLE IF NOT EXISTS order_items (
    id SERIAL PRIMARY KEY,
    order_id TEXT NOT NULL,
    item TEXT NOT NULL,
    quantity_ordered INT NOT NULL
);
