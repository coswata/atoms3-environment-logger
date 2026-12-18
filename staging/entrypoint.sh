#!/bin/sh
# リポジトリの配置例 (.htaccess.example) をそのまま使い、認証ファイルと
# 設定ファイルの置き場所だけステージング用に差し替える。
set -e
mkdir -p /var/www/html /var/www/private
cp -r /app/server/public/. /var/www/html/
sed 's|/PATH/OUTSIDE/PUBLIC/.htpasswd|/var/www/private/.htpasswd|' \
    /app/server/public/.htaccess.example > /var/www/html/.htaccess
VIEWER_USER=${STAGING_VIEWER_USER:-viewer}
HASH=$(php -r '$pw = trim(file_get_contents("/run/secrets-staging/viewer-password.txt")); echo "{SHA}" . base64_encode(sha1($pw, true));')
printf '%s:%s\n' "$VIEWER_USER" "$HASH" > /var/www/private/.htpasswd
cp /run/secrets-staging/config.php /var/www/private/config.php
chown -R www-data:www-data /var/www/private
chmod 640 /var/www/private/.htpasswd /var/www/private/config.php
exec apache2-foreground
