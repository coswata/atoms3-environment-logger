<?php
declare(strict_types=1);

const BODY_LIMIT = 4096;
// 測定時刻の受け付け範囲（サーバー時刻との差、秒）。変えるときはこの1か所だけを変える。
const MEASURED_AT_TOLERANCE_SECONDS = 21600;
const SIGNED_HEADERS = [
    'device' => ['X-Device-Id', DEVICE_NAME],
    'timestamp' => ['X-Request-Timestamp', '/\A(?:0|[1-9][0-9]{0,11})\z/'],
    'nonce' => ['X-Request-Nonce', '/\A[a-f0-9]{32}\z/'],
    'signature' => ['X-Request-Signature', '/\Av1=[a-f0-9]{64}\z/'],
];

function requestBody(): string
{
    if (!preg_match('~\Aapplication/json(?:\s*;\s*charset=utf-8)?\z~i', $_SERVER['CONTENT_TYPE'] ?? '')) {
        throw new RequestError(415);
    }
    if (($_SERVER['CONTENT_LENGTH'] ?? 0) > BODY_LIMIT) {
        throw new RequestError(413);
    }
    $body = file_get_contents('php://input', false, null, 0, BODY_LIMIT + 1);
    if ($body === false) {
        throw new RuntimeException();
    }
    if (strlen($body) > BODY_LIMIT) {
        throw new RequestError(413);
    }
    return $body;
}

// 認証の早い失敗でも、本物の署名検証と同じ形の HMAC を1回計算してから
// 401 を返す。失敗理由を応答時間から推測しにくくするためのもので、
// 処理経路の差（DB アクセスは認証成功後だけ等）まで無くなるわけではない。
function burnHmac(string $body, array $values): void
{
    $canonical = implode("\n", [
        'environment-readings-v1', 'POST', 'readings', $values['device'] ?? '',
        $values['timestamp'] ?? '', $values['nonce'] ?? '', strlen($body), hash('sha256', $body),
    ]) . "\n";
    $mac = hash_hmac('sha256', $canonical, hex2bin(str_repeat('0', 64)));
    hash_equals('v1=' . $mac, $values['signature'] ?? '');
}

function reject401(string $body, array $values): never
{
    burnHmac($body, $values);
    throw new RequestError(401);
}

function authenticate(array $devices, string $body, int $now): string
{
    $values = [];
    foreach (SIGNED_HEADERS as $field => [$name, $pattern]) {
        $values[$field] = $_SERVER['HTTP_' . strtoupper(str_replace('-', '_', $name))] ?? '';
    }
    foreach (SIGNED_HEADERS as $field => [$name, $pattern]) {
        if (!preg_match($pattern, $values[$field])) {
            reject401($body, $values);
        }
    }
    $name = $values['device'];
    $device = $devices[$name] ?? [];
    $keys = $device['keys'] ?? null;
    if (($device['enabled'] ?? false) !== true || !is_array($keys) || !array_is_list($keys)
        || count($keys) < 1 || count($keys) > 2 || abs($now - (int)$values['timestamp']) > 300) {
        reject401($body, $values);
    }
    // 鍵の形式は署名検証の前に全部確認する。1つでも不正ならダミー計算で401。
    foreach ($keys as $hex) {
        if (!is_string($hex) || !preg_match('/\A[0-9a-f]{64}\z/', $hex)) {
            reject401($body, $values);
        }
    }
    $canonical = implode("\n", [
        'environment-readings-v1', 'POST', 'readings', $name, $values['timestamp'],
        $values['nonce'], strlen($body), hash('sha256', $body),
    ]) . "\n";
    $valid = false;
    foreach ($keys as $hex) {
        $mac = hash_hmac('sha256', $canonical, hex2bin($hex));
        $valid = hash_equals('v1=' . $mac, $values['signature']) || $valid;
    }
    if (!$valid) {
        throw new RequestError(401);
    }
    return $name;
}

// ビット番号ごとの必須項目と上下限。raw のみ片方の失敗を許す。
const SENSOR_GROUPS = [
    0 => ['sht3x_temp_c100' => [-4000, 8500], 'sht3x_humidity_rh100' => [0, 10000]],
    1 => ['qmp6988_temp_c100' => [-4000, 8500], 'qmp6988_pressure_pa' => [30000, 110000]],
    2 => ['scd40_temp_c100' => [-4000, 8500], 'scd40_humidity_rh100' => [0, 10000],
          'scd40_co2_ppm' => [0, 40000]],
    3 => ['sgp30_tvoc_ppb' => [0, 60000], 'sgp30_eco2_ppm' => [0, 60000]],
    4 => ['sgp30_raw_h2' => [0, 65535], 'sgp30_raw_ethanol' => [0, 65535]],
];

function validateReading(string $body, int $now): array
{
    try {
        $reading = json_decode($body, false, 4, JSON_THROW_ON_ERROR);
    } catch (JsonException) {
        throw new RequestError(400);
    }
    $time = $reading->measured_at ?? null;
    $flags = $reading->error_flags ?? null;
    if (!is_object($reading) || !is_int($time) || abs($now - $time) > MEASURED_AT_TOLERANCE_SECONDS
        || !is_int($flags) || $flags < 0 || $flags > 31) {
        throw new RequestError(400);
    }
    $fields = (array)$reading;
    $expected = 2;
    foreach (SENSOR_GROUPS as $bit => $group) {
        $expected += count($group);
        $missing = 0;
        foreach ($group as $key => [$min, $max]) {
            if (!array_key_exists($key, $fields)) {
                throw new RequestError(400);
            }
            $value = $fields[$key];
            if ($value === null) {
                ++$missing;
            } elseif (!is_int($value) || $value < $min || $value > $max) {
                throw new RequestError(400);
            }
        }
        $failed = (bool)($flags & (1 << $bit));
        if ($failed !== ($missing > 0) || ($failed && $bit !== 4 && $missing !== count($group))) {
            throw new RequestError(400);
        }
    }
    // 正常な名前・整数・null にコロンは出現しない。デコード時に潰れた重複も拒否する。
    if (count($fields) !== $expected || substr_count($body, ':') !== $expected) {
        throw new RequestError(400);
    }
    return array_diff_key($fields, SENSOR_GROUPS[4]);
}
