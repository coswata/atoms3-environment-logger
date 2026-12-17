<?php
declare(strict_types=1);

// 公開領域外の config.php に複製し、空欄を設定する。設置手順は docs/server.md を参照。
return [
    'db' => [
        'dsn' => '', // mysql:host=example.com;dbname=example;charset=utf8mb4
        'user' => '',
        'password' => '',
    ],
    'devices' => [
        'example-device' => [
            'device_id' => 1,
            'enabled' => false,
            'keys' => [], // 端末専用の32バイト乱数を小文字16進で1本、移行中のみ2本
        ],
    ],
    'display_timezone' => 'UTC', // 例 Asia/Tokyo
    'detail_log' => false,
    'allow_http_for_tests' => false, // 本番での有効化は禁止
];
