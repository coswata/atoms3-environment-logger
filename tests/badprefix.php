<?php
declare(strict_types=1);

// 接頭辞に使えない文字を含む設定。configuration() が拒否し500になることを確かめる専用。
$config = require __DIR__ . '/site.php';
$config['table_prefix'] = 'bad-prefix;';
return $config;
