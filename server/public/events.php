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
$name = authenticate($config['devices'], $body, $now, 'events');
$event = validateEvent($body, $now);
$id = $config['devices'][$name]['device_id'];
saveEvent(connectDb($config['db']), $id, $name, $event);
if ($config['detail_log']) {
    error_log("イベント受信 device_id=$id event_type=" . $event['event_type']
        . " occurred_at=" . $event['occurred_at']);
}
sendJson(200, ['ok' => true]);
