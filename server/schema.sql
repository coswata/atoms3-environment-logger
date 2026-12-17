-- 時刻はすべて UTC。端末名は大文字と小文字を区別する。
CREATE TABLE devices (
    device_id SMALLINT UNSIGNED NOT NULL,
    name VARCHAR(64) NOT NULL,
    last_received_at DATETIME(0) NULL,
    PRIMARY KEY (device_id),
    CHECK (device_id BETWEEN 1 AND 65535),
    UNIQUE KEY (name)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE readings (
    device_id SMALLINT UNSIGNED NOT NULL,
    measured_at DATETIME(0) NOT NULL,
    sht3x_temp_c100 SMALLINT NULL,
    sht3x_humidity_rh100 SMALLINT UNSIGNED NULL,
    scd40_temp_c100 SMALLINT NULL,
    scd40_humidity_rh100 SMALLINT UNSIGNED NULL,
    scd40_co2_ppm SMALLINT UNSIGNED NULL,
    qmp6988_temp_c100 SMALLINT NULL,
    qmp6988_pressure_pa MEDIUMINT UNSIGNED NULL,
    sgp30_tvoc_ppb SMALLINT UNSIGNED NULL,
    sgp30_eco2_ppm SMALLINT UNSIGNED NULL,
    error_flags TINYINT UNSIGNED NOT NULL,
    PRIMARY KEY (device_id, measured_at),
    FOREIGN KEY (device_id) REFERENCES devices (device_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
