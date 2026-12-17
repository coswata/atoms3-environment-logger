<?php
declare(strict_types=1);

require_once dirname(__DIR__) . '/src/bootstrap.php';
require_once dirname(__DIR__) . '/src/database.php';
require_once dirname(__DIR__) . '/src/dashboard.php';

$config = viewerConfig();
$period = $_GET['period'] ?? '24h';
$device = $_GET['device'] ?? null;
if (!is_string($period) || !isset(PERIODS[$period])
    || ($device !== null && (!is_string($device) || !preg_match(DEVICE_NAME, $device)))
    || array_diff(array_keys($_GET), ['period', 'device'])) {
    throw new RequestError(400);
}
$db = connectDb($config['db']);
// 受信が重なっても現在値、受信時刻、平均を同じスナップショットで読む。
queryDb($db, 'SET TRANSACTION ISOLATION LEVEL REPEATABLE READ');
$db->beginTransaction();
$data = dashboard($db, $period, $device, time());
$db->commit();
$data['timezone'] = $config['display_timezone'];
sendJson(200, $data);
