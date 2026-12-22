<?php
declare(strict_types=1);

// 期間の長さと集計幅（秒）
const PERIODS = [
    '6h' => [21600, 60],
    '12h' => [43200, 60],
    '24h' => [86400, 60],
    '7d' => [604800, 600],
    '30d' => [2592000, 3600],
];

function dashboard(PDO $db, string $period, ?string $device, int $now): array
{
    [$duration, $step] = PERIODS[$period];
    $start = $now - $duration + 1;
    $limit = intdiv($duration, $step) + 1;
    $devicesTable = tableName('devices');
    $readingsTable = tableName('readings');
    $devices = queryDb($db, "SELECT device_id, name, UNIX_TIMESTAMP(last_received_at) AS received
                             FROM $devicesTable ORDER BY device_id")->fetchAll();
    $names = array_column($devices, 'name');
    $device ??= $names[0] ?? null;
    $result = [
        'devices' => $names, 'device' => $device, 'last_received_at' => null, 'latest' => null,
        'start' => $start, 'end' => $now, 'step' => $step, 'points' => [],
    ];
    if ($device === null) {
        return $result;
    }
    $index = array_search($device, $names, true);
    if ($index === false) {
        throw new RequestError(400);
    }
    $selected = $devices[$index];
    $id = (int)$selected['device_id'];
    $result['last_received_at'] = $selected['received'] === null ? null : (int)$selected['received'];
    $columns = implode(', ', METRICS);
    $latest = queryDb($db, "SELECT UNIX_TIMESTAMP(measured_at) AS measured_at, $columns, error_flags
        FROM $readingsTable WHERE device_id = ? ORDER BY measured_at DESC LIMIT 1", [$id])->fetch();
    if ($latest !== false) {
        $result['latest'] = array_map(static fn($n) => $n === null ? null : (int)$n, $latest);
    }

    // SQL へ展開する列名と数値は固定表からだけ取得。範囲条件は主キーを使える形に保つ。
    $averages = implode(', ', array_map(static fn($field) => "AVG($field) AS $field", METRICS));
    $rows = queryDb($db, "SELECT (UNIX_TIMESTAMP(measured_at) DIV $step) * $step AS bucket, $averages
        FROM $readingsTable WHERE device_id = ? AND measured_at BETWEEN ? AND ?
        GROUP BY bucket ORDER BY bucket LIMIT $limit",
        [$id, gmdate('Y-m-d H:i:s', $start), gmdate('Y-m-d H:i:s', $now)]);
    foreach ($rows as $row) {
        $row['bucket'] = (int)$row['bucket'];
        foreach (METRICS as $field) {
            if ($row[$field] !== null) {
                $row[$field] = (float)$row[$field];
            }
        }
        $result['points'][] = $row;
    }
    return $result;
}
