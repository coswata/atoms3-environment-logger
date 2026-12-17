FROM php:8.3-cli@sha256:3a3bc77fbf3adaa14a79e64d31d868f54ab2e36306f5896ddbded855266e9753
RUN docker-php-ext-install pdo_mysql
WORKDIR /app
CMD ["php", "-d", "display_errors=0", "-S", "0.0.0.0:8080", "-t", "/app/server/public", "/app/tests/router.php"]
