<?php
declare(strict_types=1);

const METRICS = [
    'sht3x_temp_c100', 'sht3x_humidity_rh100',
    'scd40_temp_c100', 'scd40_humidity_rh100', 'scd40_co2_ppm',
    'qmp6988_temp_c100', 'qmp6988_pressure_pa', 'sgp30_tvoc_ppb', 'sgp30_eco2_ppm',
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
        $columns = [...METRICS, 'error_flags'];
        $names = implode(', ', $columns);
        $old = queryDb($db, "SELECT $names FROM readings WHERE device_id = ? AND measured_at = ?",
            [$id, $at])->fetch();
        if ($old === false) {
            $values = [$id, $at];
            foreach ($columns as $column) {
                $values[] = $row[$column];
            }
            $slots = implode(', ', array_fill(0, count($values), '?'));
            queryDb($db, "INSERT INTO readings (device_id, measured_at, $names) VALUES ($slots)", $values);
        } else {
            foreach ($columns as $column) {
                $value = $old[$column] === null ? null : (int)$old[$column];
                if ($value !== $row[$column]) {
                    throw new RequestError(409);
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
