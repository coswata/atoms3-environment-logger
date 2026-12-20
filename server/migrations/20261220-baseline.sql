-- 既存DBへSGP30ベースライン表を追加する（2026-12-20）。
-- 前提: 案Bスキーマ（20261220-schema-b.sql）適用済みのDB。管理用アカウントで1回だけ実行する。
-- 新規設置ではこのファイルは不要（schema.sql に sensor_baselines が含まれる）。
SET time_zone = '+00:00';

CREATE TABLE sensor_baselines (
    device_id SMALLINT UNSIGNED NOT NULL,
    sensor_type VARCHAR(32) NOT NULL,
    eco2_code SMALLINT UNSIGNED NOT NULL,
    tvoc_code SMALLINT UNSIGNED NOT NULL,
    saved_at DATETIME(0) NOT NULL,
    PRIMARY KEY (device_id, sensor_type),
    FOREIGN KEY (device_id, sensor_type) REFERENCES sensors (device_id, sensor_type)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
