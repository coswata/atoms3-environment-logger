<?php
declare(strict_types=1);

require_once dirname(__DIR__) . '/src/bootstrap.php';
require_once dirname(__DIR__) . '/src/ingest.php';
require_once dirname(__DIR__) . '/src/database.php';

$config = configuration();
requireTransport($config);
if ($_SERVER['REQUEST_METHOD'] !== 'POST' || ($_SERVER['QUERY_STRING'] ?? '') !== '') {
    throw new RequestError(400);
}
$body = requestBody();
$now = time();
$name = authenticate($config['devices'], $body, $now, 'baseline');
$request = validateBaseline($body);
$id = $config['devices'][$name]['device_id'];
$db = connectDb($config['db']);
if ($request['fetch']) {
    sendJson(200, ['ok' => true, 'baseline' => fetchBaseline($db, $id)]);
}
$stored = saveBaseline($db, $id, $name, $request['eco2_code'], $request['tvoc_code']);
if ($config['detail_log']) {
    error_log("ベースライン受信 device_id=$id stored=" . ($stored ? 'yes' : 'no'));
}
sendJson(200, ['ok' => true, 'stored' => $stored]);
