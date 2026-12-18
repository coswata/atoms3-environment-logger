FROM php:8.3-apache@sha256:9e14c660ec07090d1d76cfaeecfe4f17808e661457aeec71b25bbc8d00dcf78d
RUN docker-php-ext-install pdo_mysql && a2enmod ssl
COPY vhost-ssl.conf /etc/apache2/sites-available/staging-ssl.conf
RUN a2ensite staging-ssl && a2dissite 000-default; a2dissite default-ssl || true
COPY entrypoint.sh /usr/local/bin/staging-entrypoint.sh
RUN chmod +x /usr/local/bin/staging-entrypoint.sh
ENTRYPOINT ["/usr/local/bin/staging-entrypoint.sh"]
