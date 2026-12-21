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

// テーブル接頭辞（既定は空）。connectDb が設定から受け取って差し替える。
// configuration() は英数字とアンダースコアだけの値しか通さないため、
// テーブル名として SQL へそのまま埋め込んでよい。
$GLOBALS['table_prefix'] = '';

function tableName(string $base): string
{
    return $GLOBALS['table_prefix'] . $base;
}

function queryDb(PDO $db, string $sql, array $params = []): PDOStatement
{
    $statement = $db->prepare($sql);
    $statement->execute($params);
    return $statement;
}

function connectDb(array $config): PDO
{
    $GLOBALS['table_prefix'] = $config['table_prefix'] ?? '';
    $db = new PDO($config['db']['dsn'], $config['db']['user'], $config['db']['password'], [
        PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
        PDO::ATTR_EMULATE_PREPARES => false,
        PDO::ATTR_DEFAULT_FETCH_MODE => PDO::FETCH_ASSOC,
    ]);
    queryDb($db, "SET time_zone = '+00:00'");
    return $db;
}

function saveReading(PDO $db, int $id, string $name, array $row): void
{
    $devices = tableName('devices');
    $sensors = tableName('sensors');
    $readings = tableName('sensor_readings');
    $db->beginTransaction();
    try {
        // 端末行の排他ロックで同じ端末の挿入・再送を直列化する。
        // どちらの一意制約で衝突しても対応を検査し、失敗時は受信時刻も戻す。
        queryDb($db, "INSERT INTO $devices (device_id, name) VALUES (?, ?)
                      ON DUPLICATE KEY UPDATE device_id = device_id", [$id, $name]);
        $registered = queryDb($db, "SELECT name FROM $devices WHERE device_id = ? FOR UPDATE", [$id]);
        if ($registered->fetchColumn() !== $name) {
            throw new RuntimeException();
        }
        $at = gmdate('Y-m-d H:i:s', $row['measured_at']);
        $names = implode(', ', READING_COLUMNS);
        foreach (SENSOR_LAYOUT as $type => $layout) {
            queryDb($db, "INSERT INTO $sensors (device_id, sensor_type) VALUES (?, ?)
                          ON DUPLICATE KEY UPDATE device_id = device_id", [$id, $type]);
            $values = array_fill_keys(READING_COLUMNS, null);
            foreach ($layout['fields'] as $column => $field) {
                $values[$column] = $row[$field];
            }
            $values['error_flags'] = $row['error_flags'] & $layout['error_bits'];
            $old = queryDb($db, "SELECT $names FROM $readings
                                 WHERE device_id = ? AND sensor_type = ? AND measured_at = ?",
                [$id, $type, $at])->fetch();
            if ($old === false) {
                $insert = [$id, $type, $at];
                foreach (READING_COLUMNS as $column) {
                    $insert[] = $values[$column];
                }
                $slots = implode(', ', array_fill(0, count($insert), '?'));
                queryDb($db, "INSERT INTO $readings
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
        queryDb($db, "UPDATE $devices SET last_received_at = UTC_TIMESTAMP() WHERE device_id = ?", [$id]);
        $db->commit();
    } catch (Throwable $e) {
        $db->rollBack();
        throw $e;
    }
}

function saveEvent(PDO $db, int $id, string $name, array $event): void
{
    $devices = tableName('devices');
    $events = tableName('events');
    $db->beginTransaction();
    try {
        // saveReading と同じく、端末行の排他ロックで同じ端末の保存を直列化する。
        queryDb($db, "INSERT INTO $devices (device_id, name) VALUES (?, ?)
                      ON DUPLICATE KEY UPDATE device_id = device_id", [$id, $name]);
        $registered = queryDb($db, "SELECT name FROM $devices WHERE device_id = ? FOR UPDATE", [$id]);
        if ($registered->fetchColumn() !== $name) {
            throw new RuntimeException();
        }
        $at = gmdate('Y-m-d H:i:s', $event['occurred_at']);
        $json = json_encode($event['detail'], JSON_THROW_ON_ERROR | JSON_UNESCAPED_UNICODE);
        $old = queryDb($db, "SELECT detail FROM $events
                             WHERE device_id = ? AND occurred_at = ? AND event_type = ?",
            [$id, $at, $event['event_type']])->fetch();
        if ($old === false) {
            queryDb($db, "INSERT INTO $events (device_id, occurred_at, event_type, detail)
                          VALUES (?, ?, ?, ?)", [$id, $at, $event['event_type'], $json]);
        } else {
            // 同じイベントの再送は保存し直さない。内容が違えば409で上書きしない。
            // MySQL の JSON はキー順を正規化するため、連想配列として比較する。
            $stored = json_decode((string)$old['detail'], true, 4, JSON_THROW_ON_ERROR);
            if ($stored != $event['detail']) {
                throw new RequestError(409);
            }
        }
        if ($event['event_type'] === 'boot') {
            queryDb($db, "UPDATE $devices SET firmware_version = ?, last_received_at = UTC_TIMESTAMP()
                          WHERE device_id = ?", [$event['detail']['firmware_version'], $id]);
        } else {
            queryDb($db, "UPDATE $devices SET last_received_at = UTC_TIMESTAMP()
                          WHERE device_id = ?", [$id]);
        }
        $db->commit();
    } catch (Throwable $e) {
        $db->rollBack();
        throw $e;
    }
}

// ベースラインを更新するかの判定。どちらかのコードが保存済みから
// 3%以上変化したときだけ更新する（0 は「変化なし」と同列に扱わず、
// 0からの変化は値が出たこと自体を変化とみなす）。
function baselineChanged(int $old, int $new): bool
{
    if ($old === 0) {
        return $new !== 0;
    }
    return abs($new - $old) * 100 >= $old * 3;
}

function saveBaseline(PDO $db, int $id, string $name, int $eco2, int $tvoc): bool
{
    $devices = tableName('devices');
    $sensors = tableName('sensors');
    $baselines = tableName('sensor_baselines');
    $db->beginTransaction();
    try {
        // saveReading と同じく、端末行の排他ロックで直列化する。
        queryDb($db, "INSERT INTO $devices (device_id, name) VALUES (?, ?)
                      ON DUPLICATE KEY UPDATE device_id = device_id", [$id, $name]);
        $registered = queryDb($db, "SELECT name FROM $devices WHERE device_id = ? FOR UPDATE", [$id]);
        if ($registered->fetchColumn() !== $name) {
            throw new RuntimeException();
        }
        queryDb($db, "INSERT INTO $sensors (device_id, sensor_type) VALUES (?, ?)
                      ON DUPLICATE KEY UPDATE device_id = device_id", [$id, 'sgp30']);
        $old = queryDb($db, "SELECT eco2_code, tvoc_code FROM $baselines
                             WHERE device_id = ? AND sensor_type = ? FOR UPDATE",
            [$id, 'sgp30'])->fetch();
        $stored = false;
        if ($old === false) {
            queryDb($db, "INSERT INTO $baselines
                          (device_id, sensor_type, eco2_code, tvoc_code, saved_at)
                          VALUES (?, ?, ?, ?, UTC_TIMESTAMP())", [$id, 'sgp30', $eco2, $tvoc]);
            $stored = true;
        } elseif (baselineChanged((int)$old['eco2_code'], $eco2)
            || baselineChanged((int)$old['tvoc_code'], $tvoc)) {
            // どちらかが大きく変わったら、組で新しい値と保存時刻に更新する。
            queryDb($db, "UPDATE $baselines SET eco2_code = ?, tvoc_code = ?,
                          saved_at = UTC_TIMESTAMP()
                          WHERE device_id = ? AND sensor_type = ?",
                [$eco2, $tvoc, $id, 'sgp30']);
            $stored = true;
        }
        queryDb($db, "UPDATE $devices SET last_received_at = UTC_TIMESTAMP() WHERE device_id = ?", [$id]);
        $db->commit();
        return $stored;
    } catch (Throwable $e) {
        $db->rollBack();
        throw $e;
    }
}

// 保存から7日を超えた値は配らない（古いベースラインは誤差の元になる）。
function fetchBaseline(PDO $db, int $id): ?array
{
    $baselines = tableName('sensor_baselines');
    $row = queryDb($db, "SELECT eco2_code, tvoc_code, UNIX_TIMESTAMP(saved_at) AS saved_at
                         FROM $baselines
                         WHERE device_id = ? AND sensor_type = ?
                           AND saved_at >= UTC_TIMESTAMP() - INTERVAL 7 DAY",
        [$id, 'sgp30'])->fetch();
    if ($row === false) {
        return null;
    }
    return ['eco2_code' => (int)$row['eco2_code'], 'tvoc_code' => (int)$row['tvoc_code'],
            'saved_at' => (int)$row['saved_at']];
}
