#!/bin/sh
# ステージング専用のプライベート CA とサーバー証明書を生成する。
# ファームは接続先 CA を NVS の srv_ca_file でピン留めする方式なので、
# この CA がそのまま正規の構成になる（公開 CA は要らない）。
# SAN は .env の STAGING_SAN（カンマ区切り、例: IP:192.168.1.10,DNS:env-logger.local）。
set -eu
cd "$(dirname "$0")"
if [ -f .env ]; then
    set -a
    # shellcheck disable=SC1091
    . ./.env
    set +a
fi
SAN=${STAGING_SAN:-IP:192.168.1.10,DNS:env-logger.local}
SERVER_NAME=${STAGING_SERVER_NAME:-env-logger.local}
mkdir -p certs
umask 077
if [ ! -f certs/ca.key ]; then
    # keyUsage / basicConstraints を明示しないと、厳格な検証系
    # （Python の ssl 等）が「CA 証明書として不適」と弾く。
    openssl req -x509 -newkey rsa:2048 -nodes \
        -keyout certs/ca.key -out certs/ca.crt -days 3650 \
        -subj "/CN=atoms3-environment-logger staging CA" \
        -addext "basicConstraints=critical,CA:TRUE" \
        -addext "keyUsage=critical,keyCertSign,cRLSign"
fi
cat > certs/server.ext <<EOF
subjectAltName=$SAN
extendedKeyUsage=serverAuth
keyUsage=digitalSignature,keyEncipherment
basicConstraints=CA:FALSE
EOF
openssl req -newkey rsa:2048 -nodes \
    -keyout certs/server.key -out certs/server.csr \
    -subj "/CN=$SERVER_NAME"
openssl x509 -req -in certs/server.csr \
    -CA certs/ca.crt -CAkey certs/ca.key -CAcreateserial \
    -out certs/server.crt -days 825 -extfile certs/server.ext
rm -f certs/server.csr certs/ca.srl
chmod 600 certs/ca.key certs/server.key
chmod 644 certs/ca.crt certs/server.crt
echo "生成しました: certs/ca.crt（端末の srv_ca_file にはこちらを入れる）, certs/server.crt"
echo "SAN: $SAN"
