-- 既存DBを案Bスキーマへ移行する（2026-12-20）。
-- 前提: 旧 schema.sql（横持ち readings）適用済みのDB。管理用アカウントで1回だけ実行する。
-- 旧 readings は readings_backup_20261220 として残し、削除しない。
-- 新規設置ではこのファイルは不要（schema.sql をそのまま適用する）。
SET time_zone = '+00:00';

ALTER TABLE devices
    ADD COLUMN location VARCHAR(128) NULL AFTER name,
    ADD COLUMN firmware_version VARCHAR(32) NULL AFTER location;

CREATE TABLE sensors (
    device_id SMALLINT UNSIGNED NOT NULL,
    sensor_type VARCHAR(32) NOT NULL,
    PRIMARY KEY (device_id, sensor_type),
    FOREIGN KEY (device_id) REFERENCES devices (device_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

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

INSERT INTO sensors (device_id, sensor_type)
SELECT DISTINCT device_id, 'sht3x' FROM readings
UNION SELECT DISTINCT device_id, 'qmp6988' FROM readings
UNION SELECT DISTINCT device_id, 'scd4x' FROM readings
UNION SELECT DISTINCT device_id, 'sgp30' FROM readings;

INSERT INTO sensor_readings
    (device_id, sensor_type, measured_at, temp_c100, humidity_rh100, co2_ppm,
     pressure_pa, tvoc_ppb, eco2_ppm, error_flags)
SELECT device_id, 'sht3x', measured_at, sht3x_temp_c100, sht3x_humidity_rh100,
       NULL, NULL, NULL, NULL, error_flags & 1 FROM readings
UNION ALL
SELECT device_id, 'qmp6988', measured_at, qmp6988_temp_c100, NULL,
       NULL, qmp6988_pressure_pa, NULL, NULL, error_flags & 2 FROM readings
UNION ALL
SELECT device_id, 'scd4x', measured_at, scd40_temp_c100, scd40_humidity_rh100, scd40_co2_ppm,
       NULL, NULL, NULL, error_flags & 4 FROM readings
UNION ALL
SELECT device_id, 'sgp30', measured_at, NULL, NULL,
       NULL, NULL, sgp30_tvoc_ppb, sgp30_eco2_ppm, error_flags & 24 FROM readings;

RENAME TABLE readings TO readings_backup_20261220;

-- 変換からリネームまでの間に旧形式で届いた行を取り込む（取り込み済みは対象外）。
INSERT IGNORE INTO sensors (device_id, sensor_type)
SELECT DISTINCT device_id, 'sht3x' FROM readings_backup_20261220
UNION SELECT DISTINCT device_id, 'qmp6988' FROM readings_backup_20261220
UNION SELECT DISTINCT device_id, 'scd4x' FROM readings_backup_20261220
UNION SELECT DISTINCT device_id, 'sgp30' FROM readings_backup_20261220;

INSERT INTO sensor_readings
    (device_id, sensor_type, measured_at, temp_c100, humidity_rh100, co2_ppm,
     pressure_pa, tvoc_ppb, eco2_ppm, error_flags)
SELECT b.device_id, 'sht3x', b.measured_at, b.sht3x_temp_c100, b.sht3x_humidity_rh100,
       NULL, NULL, NULL, NULL, b.error_flags & 1 FROM readings_backup_20261220 b
WHERE NOT EXISTS (SELECT 1 FROM sensor_readings s
                  WHERE s.device_id = b.device_id AND s.sensor_type = 'sht3x'
                    AND s.measured_at = b.measured_at)
UNION ALL
SELECT b.device_id, 'qmp6988', b.measured_at, b.qmp6988_temp_c100, NULL,
       NULL, b.qmp6988_pressure_pa, NULL, NULL, b.error_flags & 2 FROM readings_backup_20261220 b
WHERE NOT EXISTS (SELECT 1 FROM sensor_readings s
                  WHERE s.device_id = b.device_id AND s.sensor_type = 'sht3x'
                    AND s.measured_at = b.measured_at)
UNION ALL
SELECT b.device_id, 'scd4x', b.measured_at, b.scd40_temp_c100, b.scd40_humidity_rh100, b.scd40_co2_ppm,
       NULL, NULL, NULL, b.error_flags & 4 FROM readings_backup_20261220 b
WHERE NOT EXISTS (SELECT 1 FROM sensor_readings s
                  WHERE s.device_id = b.device_id AND s.sensor_type = 'sht3x'
                    AND s.measured_at = b.measured_at)
UNION ALL
SELECT b.device_id, 'sgp30', b.measured_at, NULL, NULL,
       NULL, NULL, b.sgp30_tvoc_ppb, b.sgp30_eco2_ppm, b.error_flags & 24 FROM readings_backup_20261220 b
WHERE NOT EXISTS (SELECT 1 FROM sensor_readings s
                  WHERE s.device_id = b.device_id AND s.sensor_type = 'sht3x'
                    AND s.measured_at = b.measured_at);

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
