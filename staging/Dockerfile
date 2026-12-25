FROM php:8.6-apache@sha256:2d32fba858407e43fb6693f2c90054dede2f4277c74380910c4482f4091491ac
RUN docker-php-ext-install pdo_mysql && a2enmod ssl
COPY vhost-ssl.conf /etc/apache2/sites-available/staging-ssl.conf
RUN a2ensite staging-ssl && a2dissite 000-default; a2dissite default-ssl || true
COPY entrypoint.sh /usr/local/bin/staging-entrypoint.sh
RUN chmod +x /usr/local/bin/staging-entrypoint.sh
ENTRYPOINT ["/usr/local/bin/staging-entrypoint.sh"]
