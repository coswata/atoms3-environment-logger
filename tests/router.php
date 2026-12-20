<?php
declare(strict_types=1);

// テスト用の組み込みサーバーで、認証済みの利用者だけを PHP に渡す。
if (($_SERVER['PHP_AUTH_USER'] ?? '') === 'viewer'
    && hash_equals(getenv('TEST_VIEWER'), $_SERVER['PHP_AUTH_PW'] ?? '')) {
    $_SERVER['REMOTE_USER'] = 'viewer';
}
// 未検証でも PHP_AUTH_USER は残る構成を再現する。
unset($_SERVER['PHP_AUTH_PW']);
$path = parse_url($_SERVER['REQUEST_URI'], PHP_URL_PATH);
if (in_array($path, ['/readings.php', '/events.php', '/baseline.php', '/index.php', '/data.php'], true)) {
    require dirname(__DIR__) . '/server/public' . $path;
    return true;
}
return false;
