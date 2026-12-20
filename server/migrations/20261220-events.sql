-- 既存DBへ端末イベント表を追加する（2026-12-20）。
-- 前提: 案Bスキーマ（20261220-schema-b.sql）適用済みのDB。管理用アカウントで1回だけ実行する。
-- 新規設置ではこのファイルは不要（schema.sql に events が含まれる）。
SET time_zone = '+00:00';

CREATE TABLE events (
    device_id SMALLINT UNSIGNED NOT NULL,
    occurred_at DATETIME(0) NOT NULL,
    event_type VARCHAR(32) NOT NULL,
    detail JSON NULL,
    PRIMARY KEY (device_id, occurred_at, event_type),
    FOREIGN KEY (device_id) REFERENCES devices (device_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
