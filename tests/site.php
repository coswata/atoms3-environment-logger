<?php
declare(strict_types=1);

// Compose コンテナ専用。鍵やパスワードをファイルに書き出さない。
$key = getenv('TEST_KEY');
return [
    'allow_http_for_tests' => true,
    'table_prefix' => getenv('TEST_TABLE_PREFIX') ?: '',
    'db' => [
        'dsn' => 'mysql:host=db;dbname=example;charset=utf8mb4',
        'user' => 'tester',
        'password' => getenv('TEST_DB_PASSWORD'),
    ],
    'devices' => [
        'example-device' => ['device_id' => getenv('TEST_ZERO_ID') ? 0 : 1, 'enabled' => true, 'keys' => [$key, getenv('NEXT_KEY')]],
        'disabled' => ['device_id' => 2, 'enabled' => false, 'keys' => [$key]],
        'invalid' => ['device_id' => 3, 'enabled' => true, 'keys' => [$key, 'invalid']],
        'too-many' => ['device_id' => 4, 'enabled' => true, 'keys' => [$key, $key, $key]],
        'empty' => ['device_id' => 5, 'enabled' => true, 'keys' => []],
    ],
];
