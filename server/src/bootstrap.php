<?php
declare(strict_types=1);

ini_set('display_errors', '0');
set_error_handler(static function (int $level): bool {
    if (!(error_reporting() & $level)) {
        return false;
    }
    throw new RuntimeException();
});

const ERRORS = [
    400 => ['invalid_request', 'リクエストが不正です。'],
    401 => ['authentication_failed', '認証に失敗しました。'],
    409 => ['reading_conflict', '同じ測定時刻に異なる記録があります。'],
    413 => ['payload_too_large', '本文が上限を超えています。'],
    415 => ['unsupported_media_type', '本文の形式に対応していません。'],
    500 => ['internal_error', '処理に失敗しました。'],
];

final class RequestError extends RuntimeException
{
    public function __construct(int $status)
    {
        parent::__construct('', $status);
    }
}

function sendJson(int $status, array $data): never
{
    $json = json_encode($data, JSON_THROW_ON_ERROR | JSON_UNESCAPED_UNICODE);
    http_response_code($status);
    header('Date: ' . gmdate('D, d M Y H:i:s') . ' GMT');
    header('Content-Type: application/json');
    echo $json;
    exit;
}

header('Cache-Control: no-store');
header('X-Content-Type-Options: nosniff');
set_exception_handler(static function (Throwable $exception): void {
    $status = $exception instanceof RequestError ? $exception->getCode() : 500;
    [$code, $message] = ERRORS[$status];
    sendJson($status, ['error' => compact('code', 'message')]);
});

const DEVICE_NAME = '/\A[A-Za-z0-9][A-Za-z0-9._-]{0,63}\z/';

function configuration(): array
{
    $path = getenv('ENV_LOGGER_CONFIG');
    if ($path === false) {
        $path = dirname(__DIR__) . '/config.php';
    }
    if (!str_starts_with($path, '/') || !is_file($path)) {
        throw new RuntimeException();
    }
    // 誤って PHP タグを欠いた設定ファイルも応答に混ぜない。
    ob_start();
    try {
        $config = require $path;
        if (ob_get_length() !== 0 || !is_array($config)) {
            throw new RuntimeException();
        }
    } finally {
        ob_end_clean();
    }
    $config += ['display_timezone' => 'UTC', 'detail_log' => false, 'allow_http_for_tests' => false,
                'table_prefix' => ''];
    foreach (['dsn', 'user', 'password'] as $field) {
        $value = $config['db'][$field] ?? null;
        if (!is_string($value) || $value === '') {
            throw new RuntimeException();
        }
    }
    if (!str_starts_with($config['db']['dsn'], 'mysql:')
        || !is_bool($config['allow_http_for_tests']) || !is_bool($config['detail_log'])
        || !is_string($config['table_prefix'])
        || !preg_match('/\A[A-Za-z0-9_]*\z/', $config['table_prefix'])
        || !in_array($config['display_timezone'], DateTimeZone::listIdentifiers(), true)
        || !is_array($config['devices'] ?? null)) {
        throw new RuntimeException();
    }
    $used = [];
    foreach ($config['devices'] as $name => $entry) {
        $id = $entry['device_id'] ?? null;
        if (!preg_match(DEVICE_NAME, (string)$name) || !is_int($id) || $id < 1 || $id > 65535
            || isset($used[$id]) || !is_bool($entry['enabled'] ?? null)) {
            throw new RuntimeException();
        }
        $used[$id] = true;
    }
    return $config;
}

function isHttps(): bool
{
    return in_array($_SERVER['HTTPS'] ?? '', ['on', '1'], true);
}

function requireTransport(array $config): void
{
    if (!isHttps() && !$config['allow_http_for_tests']) {
        throw new RequestError(400);
    }
}

function viewerConfig(): array
{
    $config = configuration();
    requireTransport($config);
    // 利用者のパスワード検証は手前の Web サーバーで必ず済ませる。
    if (($_SERVER['REMOTE_USER'] ?? '') === '') {
        header('WWW-Authenticate: Basic realm="Environment"');
        throw new RequestError(401);
    }
    if ($_SERVER['REQUEST_METHOD'] !== 'GET') {
        throw new RequestError(400);
    }
    return $config;
}
