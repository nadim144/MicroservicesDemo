CREATE TABLE IF NOT EXISTS products (
    item_name TEXT PRIMARY KEY,
    available_quantity INT NOT NULL
);

INSERT INTO products (item_name, available_quantity) VALUES
    ('Gaming Mouse', 15),
    ('USB-C Hub', 8),
    ('Mechanical Keyboard', 8),
    ('iPhone 16 Pro', 60),
    ('Samsung Galaxy S24 Ultra', 75),
    ('OnePlus 13', 85),
    ('Google Pixel 9 Pro', 55),
    ('Xiaomi 14 Ultra', 65),
    ('Nothing Phone 2a', 90),
    ('Vivo X100 Pro', 50),
    ('MacBook Pro 16 M4', 55),
    ('MacBook Air 15 M3', 70),
    ('Dell XPS 15', 60),
    ('Lenovo ThinkPad X1 Carbon', 80),
    ('ASUS ROG Zephyrus G16', 50),
    ('HP Spectre x360 14', 65),
    ('Microsoft Surface Laptop 7', 75)
ON CONFLICT (item_name) DO NOTHING;
