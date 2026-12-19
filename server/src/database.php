<?php
declare(strict_types=1);

// 互換ビュー readings の測定量列（閲覧側が使う送信項目名）。
const METRICS = [
    'sht3x_temp_c100', 'sht3x_humidity_rh100',
    'scd40_temp_c100', 'scd40_humidity_rh100', 'scd40_co2_ppm',
    'qmp6988_temp_c100', 'qmp6988_pressure_pa', 'sgp30_tvoc_ppb', 'sgp30_eco2_ppm',
];

// sensor_readings の列（測定量＋エラーフラグ）。
const READING_COLUMNS = [
    'temp_c100', 'humidity_rh100', 'co2_ppm', 'pressure_pa',
    'tvoc_ppb', 'eco2_ppm', 'error_flags',
];

// センサー種別ごとに、送信項目を sensor_readings の列へ対応付ける。
// error_bits は元の error_flags のうち当該センサーの失敗ビット。
// sgp30 は raw（ビット4）も同じセンサーに属するため両ビットを持つ。
const SENSOR_LAYOUT = [
    'sht3x' => [
        'fields' => ['temp_c100' => 'sht3x_temp_c100', 'humidity_rh100' => 'sht3x_humidity_rh100'],
        'error_bits' => 0b00001,
    ],
    'qmp6988' => [
        'fields' => ['temp_c100' => 'qmp6988_temp_c100', 'pressure_pa' => 'qmp6988_pressure_pa'],
        'error_bits' => 0b00010,
    ],
    'scd4x' => [
        'fields' => ['temp_c100' => 'scd40_temp_c100', 'humidity_rh100' => 'scd40_humidity_rh100',
                     'co2_ppm' => 'scd40_co2_ppm'],
        'error_bits' => 0b00100,
    ],
    'sgp30' => [
        'fields' => ['tvoc_ppb' => 'sgp30_tvoc_ppb', 'eco2_ppm' => 'sgp30_eco2_ppm'],
        'error_bits' => 0b11000,
    ],
];

function queryDb(PDO $db, string $sql, array $params = []): PDOStatement
{
    $statement = $db->prepare($sql);
    $statement->execute($params);
    return $statement;
}

function connectDb(array $config): PDO
{
    $db = new PDO($config['dsn'], $config['user'], $config['password'], [
        PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
        PDO::ATTR_EMULATE_PREPARES => false,
        PDO::ATTR_DEFAULT_FETCH_MODE => PDO::FETCH_ASSOC,
    ]);
    queryDb($db, "SET time_zone = '+00:00'");
    return $db;
}

function saveReading(PDO $db, int $id, string $name, array $row): void
{
    $db->beginTransaction();
    try {
        // 端末行の排他ロックで同じ端末の挿入・再送を直列化する。
        // どちらの一意制約で衝突しても対応を検査し、失敗時は受信時刻も戻す。
        queryDb($db, 'INSERT INTO devices (device_id, name) VALUES (?, ?)
                      ON DUPLICATE KEY UPDATE device_id = device_id', [$id, $name]);
        $registered = queryDb($db, 'SELECT name FROM devices WHERE device_id = ? FOR UPDATE', [$id]);
        if ($registered->fetchColumn() !== $name) {
            throw new RuntimeException();
        }
        $at = gmdate('Y-m-d H:i:s', $row['measured_at']);
        $names = implode(', ', READING_COLUMNS);
        foreach (SENSOR_LAYOUT as $type => $layout) {
            queryDb($db, 'INSERT INTO sensors (device_id, sensor_type) VALUES (?, ?)
                          ON DUPLICATE KEY UPDATE device_id = device_id', [$id, $type]);
            $values = array_fill_keys(READING_COLUMNS, null);
            foreach ($layout['fields'] as $column => $field) {
                $values[$column] = $row[$field];
            }
            $values['error_flags'] = $row['error_flags'] & $layout['error_bits'];
            $old = queryDb($db, "SELECT $names FROM sensor_readings
                                 WHERE device_id = ? AND sensor_type = ? AND measured_at = ?",
                [$id, $type, $at])->fetch();
            if ($old === false) {
                $insert = [$id, $type, $at];
                foreach (READING_COLUMNS as $column) {
                    $insert[] = $values[$column];
                }
                $slots = implode(', ', array_fill(0, count($insert), '?'));
                queryDb($db, "INSERT INTO sensor_readings
                              (device_id, sensor_type, measured_at, $names) VALUES ($slots)", $insert);
            } else {
                foreach (READING_COLUMNS as $column) {
                    $value = $old[$column] === null ? null : (int)$old[$column];
                    if ($value !== $values[$column]) {
                        throw new RequestError(409);
                    }
                }
            }
        }
        queryDb($db, 'UPDATE devices SET last_received_at = UTC_TIMESTAMP() WHERE device_id = ?', [$id]);
        $db->commit();
    } catch (Throwable $e) {
        $db->rollBack();
        throw $e;
    }
}
