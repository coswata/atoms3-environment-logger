-- 時刻はすべて UTC。端末名とセンサー種別は大文字と小文字を区別する。
-- 案B: 測定はセンサーごとの行（sensor_readings）に分け、測定量を列に持つ。
-- 旧形式（1測定=1行の横持ち）は互換ビュー readings で再現する。
CREATE TABLE devices (
    device_id SMALLINT UNSIGNED NOT NULL,
    name VARCHAR(64) NOT NULL,
    location VARCHAR(128) NULL,
    firmware_version VARCHAR(32) NULL,
    last_received_at DATETIME(0) NULL,
    PRIMARY KEY (device_id),
    CHECK (device_id BETWEEN 1 AND 65535),
    UNIQUE KEY (name)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE sensors (
    device_id SMALLINT UNSIGNED NOT NULL,
    sensor_type VARCHAR(32) NOT NULL,
    PRIMARY KEY (device_id, sensor_type),
    FOREIGN KEY (device_id) REFERENCES devices (device_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- error_flags は元の error_flags のうち当該センサーの失敗ビットだけを持つ
-- （sht3x=1、qmp6988=2、scd4x=4、sgp30=8 と raw の 16）。ビットはセンサー間で
-- 重ならないため、互換ビューでは合計で元の値を復元できる。
CREATE TABLE sensor_readings (
    device_id SMALLINT UNSIGNED NOT NULL,
    sensor_type VARCHAR(32) NOT NULL,
    measured_at DATETIME(0) NOT NULL,
    temp_c100 SMALLINT NULL,
    humidity_rh100 SMALLINT UNSIGNED NULL,
    co2_ppm SMALLINT UNSIGNED NULL,
    pressure_pa MEDIUMINT UNSIGNED NULL,
    tvoc_ppb SMALLINT UNSIGNED NULL,
    eco2_ppm SMALLINT UNSIGNED NULL,
    error_flags TINYINT UNSIGNED NOT NULL,
    PRIMARY KEY (device_id, sensor_type, measured_at),
    FOREIGN KEY (device_id, sensor_type) REFERENCES sensors (device_id, sensor_type)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- SGP30 ベースラインの最新値（端末・センサーごとに1件だけ保持する）。
-- 保存の判定（変化が大きいときだけ更新）と配布の期限（7日）は
-- server/src/database.php と ingest.php が担う。
CREATE TABLE sensor_baselines (
    device_id SMALLINT UNSIGNED NOT NULL,
    sensor_type VARCHAR(32) NOT NULL,
    eco2_code SMALLINT UNSIGNED NOT NULL,
    tvoc_code SMALLINT UNSIGNED NOT NULL,
    saved_at DATETIME(0) NOT NULL,
    PRIMARY KEY (device_id, sensor_type),
    FOREIGN KEY (device_id, sensor_type) REFERENCES sensors (device_id, sensor_type)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- 端末イベント（起動など）。測定とは別表にし、補足情報は detail の JSON に持つ。
-- 種別ごとの detail の形は server/src/ingest.php の検証が正本。
CREATE TABLE events (
    device_id SMALLINT UNSIGNED NOT NULL,
    occurred_at DATETIME(0) NOT NULL,
    event_type VARCHAR(32) NOT NULL,
    detail JSON NULL,
    PRIMARY KEY (device_id, occurred_at, event_type),
    FOREIGN KEY (device_id) REFERENCES devices (device_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- 互換ビュー: 旧 readings と同じ列構成・同じ値を返す。
CREATE VIEW readings AS
SELECT
    r.device_id AS device_id,
    r.measured_at AS measured_at,
    MAX(CASE WHEN r.sensor_type = 'sht3x' THEN r.temp_c100 END) AS sht3x_temp_c100,
    MAX(CASE WHEN r.sensor_type = 'sht3x' THEN r.humidity_rh100 END) AS sht3x_humidity_rh100,
    MAX(CASE WHEN r.sensor_type = 'scd4x' THEN r.temp_c100 END) AS scd40_temp_c100,
    MAX(CASE WHEN r.sensor_type = 'scd4x' THEN r.humidity_rh100 END) AS scd40_humidity_rh100,
    MAX(CASE WHEN r.sensor_type = 'scd4x' THEN r.co2_ppm END) AS scd40_co2_ppm,
    MAX(CASE WHEN r.sensor_type = 'qmp6988' THEN r.temp_c100 END) AS qmp6988_temp_c100,
    MAX(CASE WHEN r.sensor_type = 'qmp6988' THEN r.pressure_pa END) AS qmp6988_pressure_pa,
    MAX(CASE WHEN r.sensor_type = 'sgp30' THEN r.tvoc_ppb END) AS sgp30_tvoc_ppb,
    MAX(CASE WHEN r.sensor_type = 'sgp30' THEN r.eco2_ppm END) AS sgp30_eco2_ppm,
    SUM(r.error_flags) AS error_flags
FROM sensor_readings r
GROUP BY r.device_id, r.measured_at;
