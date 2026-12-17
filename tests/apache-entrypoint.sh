#!/bin/sh
# 実サーバーの配置例 (.htaccess.example) をそのまま使い、認証ファイルの
# 置き場所だけテスト用に差し替える。mod_php が REMOTE_USER を渡す構成。
set -e
cp -r /app/server/public/. /var/www/html/
sed 's|/PATH/OUTSIDE/PUBLIC/.htpasswd|/var/www/.htpasswd|' \
    /app/server/public/.htaccess.example > /var/www/html/.htaccess
HASH=$(php -r 'echo "{SHA}" . base64_encode(sha1(getenv("TEST_VIEWER"), true));')
printf 'viewer:%s\n' "$HASH" > /var/www/.htpasswd
chmod 644 /var/www/.htpasswd
printf '<Directory /var/www/html>\n    AllowOverride All\n</Directory>\n' \
    > /etc/apache2/conf-enabled/allow-override.conf
exec apache2-foreground
