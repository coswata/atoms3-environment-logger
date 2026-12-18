# ステージング環境（Docker）

さくら等の本番サーバーの前に、LAN 内のマシンでサーバー側一式
（Apache+PHP、MySQL、HTTPS、閲覧 Basic 認証、受信 HMAC 認証）を
実働確認するための Docker Compose 構成。サーバーコードは
リポジトリの `server/` をそのまま使い、配置例 `.htaccess.example`
もそのまま使う。

ファームは接続先 CA を NVS の `srv_ca_file` でピン留めする方式なので、
ステージングはプライベート CA が正規の構成であり、公開 CA は要らない。

## 置いてはいけないもの

このディレクトリに生成される実設定・鍵・証明書はコミットしない
（`.gitignore` で除外される）。

- `.env`（DB パスワード等）
- `certs/`（CA とサーバー証明書・秘密鍵）
- `secrets/`（`config.php`、閲覧パスワード、端末 HMAC 鍵。`*.example` だけ追跡対象）

## 構築手順

```sh
cd staging
cp .env.example .env
# .env を編集する: 接続先アドレス（STAGING_SAN / STAGING_SERVER_NAME）と
# DB パスワード（長い乱数）を自分の環境に合わせる。
./generate-certs.sh

mkdir -p secrets
openssl rand -hex 24 > secrets/viewer-password.txt   # 閲覧 Basic 認証のパスワード
openssl rand -hex 32 > secrets/device-key.txt        # 端末の HMAC 鍵（64桁16進）
cp secrets/config.php.example secrets/config.php
# config.php を編集する: DB パスワードと、devices の端末名・keys
# （device-key.txt と同じ値）を合わせる。
chmod 600 secrets/* .env

docker compose up -d
```

- 待ち受けは `https://<STAGING_SAN のアドレス>:<STAGING_HTTPS_PORT>/`。
- DB は初回起動時に `server/schema.sql` で初期化され、データは
  名前付き volume（既定 `atoms3-staging-mysql-data`）に永続化する。
- 端末の NVS には、`srv_host` / `srv_port` に上記アドレスとポート、
  `srv_ca_file` に `certs/ca.crt`（CA 証明書）の中身を入れる。

## 疎通確認手順

```sh
BASE=https://192.168.1.10:8443   # 自分の環境のアドレスに読み替える
# 未認証は画面・静的ファイルとも 401
curl -sk -o /dev/null -w '%{http_code}\n' $BASE/
# 閲覧パスワードで画面 200（パスワードはファイルから読む）
curl -sk -o /dev/null -w '%{http_code}\n' -u "viewer:$(cat secrets/viewer-password.txt)" $BASE/
# 時刻合わせは Basic に阻まれず PHP に届き、401 JSON が返る
curl -sk "$BASE/readings.php?mode=timeset"
# 署名なし POST は 401
curl -sk -o /dev/null -w '%{http_code}\n' -X POST $BASE/readings.php
```

署名付き POST の保存確認は、署名の作り方が `tests/integration.py` の
`sign()` と同じ（`environment-readings-v1` 形式）。鍵は
`secrets/device-key.txt` を使い、保存後に画面側 `data.php` で
最新値として読めること、再起動後も行が残ることを確認する。

## 既定値について

Compose のプロジェクト名（`atoms3-environment-logger`）、volume 名
（`atoms3-staging-mysql-data`）、HTTPS ポート（8443）は、
最初にこの構成で構築したステージングの実物と揃えてある。
使い捨ての検証では `-p` や `STAGING_HTTPS_PORT` / `STAGING_VOLUME_NAME`
を変えて分離すること。
