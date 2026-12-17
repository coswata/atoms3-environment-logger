<?php
declare(strict_types=1);

require_once dirname(__DIR__) . '/src/bootstrap.php';
require_once dirname(__DIR__) . '/src/ingest.php';
require_once dirname(__DIR__) . '/src/database.php';

if ($_SERVER['REQUEST_METHOD'] === 'GET' && ($_SERVER['QUERY_STRING'] ?? '') === 'mode=timeset') {
    // HTTPS の時刻合わせは設定ファイルや DB の稼働に依存しない。
    if (!isHttps()) {
        requireTransport(configuration());
    }
    throw new RequestError(401);
}

$config = configuration();
requireTransport($config);
if ($_SERVER['REQUEST_METHOD'] !== 'POST' || ($_SERVER['QUERY_STRING'] ?? '') !== '') {
    throw new RequestError(400);
}
$body = requestBody();
$now = time();
$name = authenticate($config['devices'], $body, $now);
$row = validateReading($body, $now);
$id = $config['devices'][$name]['device_id'];
saveReading(connectDb($config['db']), $id, $name, $row);
if ($config['detail_log']) {
    error_log("受信成功 device_id=$id measured_at=" . $row['measured_at']);
}
sendJson(200, ['ok' => true]);
