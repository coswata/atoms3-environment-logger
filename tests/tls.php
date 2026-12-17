<?php
declare(strict_types=1);

$config = require __DIR__ . '/site.php';
unset($config['allow_http_for_tests']);
return $config;
