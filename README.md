# atoms3-environment-logger

画面付き M5Stack AtomS3 で室内の環境を測り、10秒ごとに HTTPS で1件ずつ PHP と MySQL に記録します。端末だけでも CO₂、eCO₂、TVOC、気温、湿度を確認できます。閲覧画面では現在値、最終受信時刻、24時間・7日・30日のグラフを表示し、気温3系統と湿度2系統を比較できます。

## 用意するもの

- AtomS3（ESP32-S3）と USB データケーブル
- Unit CO2（SCD40）、Unit ENV-III（SHT3X と QMP6988）、Unit Mini TVOC/eCO2（SGP30）
- Wi-Fi と、HTTPS・Basic 認証・PHP 8.3 以上・MySQL 8 が使えるサーバー
- 開発用 PC と Python、PlatformIO Core

3つのユニットの SDA を GPIO5、SCL を GPIO6 に並列接続し、電源と GND を各ユニットに接続します。既定は 400 kHz です。別の配線では [platformio.ini](firmware/platformio.ini) の `build_flags` に `-DENV_I2C_SDA=...` と `-DENV_I2C_SCL=...` を設定して再ビルドします。[配線と測定周期](docs/hardware.md) で端子とアドレスを確認してください。

## セットアップ

1. [サーバー設置手順](docs/server.md) に従い、専用 DB に [schema.sql](server/schema.sql) を適用します。`server/public/` だけを公開し、[設定雛形](server/config.example.php) を公開領域外に複製します。端末名、1〜65535 の固有番号、端末専用の32バイト乱数鍵を登録します。閲覧には Web サーバーの Basic 認証を掛け、`readings.php` だけを除外します。
2. [設定例](firmware/tools/settings.example.txt) をリポジトリ外に複製し、値をすべて置き換えます。以下はサーバーと対応する項目の合成例です。例では公開先を `/env/` に割り当てています。

   ```ini
   name=example-device
   srv_host=example.com
   srv_port=443
   srv_path=/env/readings.php
   srv_ca_file=ca.pem
   hmac_key=<サーバーに登録した小文字16進64文字>
   ```

3. [投入と復旧](docs/provisioning.md) を読み、PC の Python 仮想環境にツールを用意します。以下の `SETTINGS` と `PORT` は設定ファイルの絶対パスと対象の USB シリアルポートを示すシェル変数です。ビルド後、パーティション配置を確認してから投入してください。**NVS 投入は領域全体を上書きします。**

   ```sh
   cd firmware
   python3 -m pip install platformio==6.2.0 esp-idf-nvs-partition-gen esptool
   pio run -e m5stack-atoms3
   python3 tools/provision_nvs.py "$SETTINGS" --port "$PORT"
   pio run -e m5stack-atoms3 -t upload --upload-port "$PORT"
   ```

4. 起動後、画面とシリアル、閲覧画面の測定時刻を確認します。以降のファームウェア更新は、信頼できる同一 LAN から `firmware/` で `python3 tools/ota_upload.py "$SETTINGS"` を実行します。設定変更には USB での NVS 再投入が必要です。

## 記録と保護

[API 契約](docs/api.md) に従って9測定値と失敗ビットを保存します。失敗値は NULL です。SGP30 の raw 値はサーバーで検証後に破棄します。通信断の補完、永続バッファ、通知、CSV 出力、自動削除はありません。[制約と容量の目安](docs/limitations.md) を参照してください。

**CO₂ の推移から在宅状況を推測できます。** HTTPS と閲覧認証を必須とし、実設定・NVS イメージ・鍵をリポジトリや公開場所に置かないでください。端末送信には HMAC、OTA には別のパスワードを使います。[セキュリティ](SECURITY.md) に運用上の注意をまとめています。

[テスト手順](tests/README.md) と [依存版](docs/libraries.md) を参照してください。本プロジェクトは BSD-3-Clause License で公開しています（[LICENSE](LICENSE) 参照）。[第三者の著作権・ライセンス表示](THIRD_PARTY_NOTICES.md) は各該当部分に適用されます。

個人利用のために公開しているプロジェクトです。Issue や Pull Request への対応は保証しません。利用は自己責任でお願いします。
