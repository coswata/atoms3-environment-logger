# 依存版と実装の出所

[platformio.ini](../firmware/platformio.ini) でボードを `m5stack-atoms3`、Arduino を使うプラットフォームを `espressif32@6.3.2` に固定する。Arduino コアはそのプラットフォームの解決に従う。カスタムパーティションは指定しない。

| 依存 | 固定版 | 根拠・用途 |
|---|---|---|
| m5stack/M5Unified | 0.3.1 | library.json、内蔵画面。MIT |
| m5stack/M5Unit-ENV | 1.7.4 | library.json、M5UnitENV.h の SCD4X・SHT3X・QMP6988。MIT |
| adafruit/Adafruit SGP30 Sensor | 2.0.3 | library.properties、IAQ・raw・湿度補正。BSD-3-Clause |
| m5stack/M5GFX | 0.3.1 | M5Unified の library.json の下限 |
| m5stack/M5UnitUnified | 0.6.3 | M5Unit-ENV の library.json の下限 |
| boschsensortec/BME68x Sensor library | 1.3.40408 | 同じく下限。パッケージの依存で、端末は BME68x を使わない |

Adafruit BusIO、M5Utility、M5HAL は参照できた依存宣言に版の指定がなく、個別固定していない。下限での組み合わせはビルド未確認。CI の `pio pkg list -e m5stack-atoms3` で実際のコア・推移依存を確認する。HTTPS は Arduino コアの WiFiClientSecure で直接送受信し、SHA-256 と HMAC は mbedTLS を使う。ArduinoHttpClient は使わない。閲覧グラフは同梱の JavaScript と Canvas で描き、外部ライブラリや CDN に依存しない。

## 共通部分

`atoms3r-cam-capture-timer` からの同期日は **2026-12-17**。以下のコピー・翻案部分の表示は [第三者表示](../THIRD_PARTY_NOTICES.md) にまとめた。共通仕様を変更するときは両方のキー、型、検証と手順の差を確認する。

- `firmware/lib/device_config` と `ota_manager` が NVS の読み出し、検証、ArduinoOTA の開始・再受付を担当する。ネットワーク識別情報の送信設定は採用しない。
- `wifi_manager` は接続順と接続世代を引き継ぎ、待ち時間をループで管理する。[採用した接続方針](provisioning.md) を参照。
- `upload_client` は Date・NTP の解析、再送判定、応答期限、署名の構造を利用する。同期状態は起動ごとにリセットし、署名対象・ヘッダー・本文は [環境記録 API](api.md) に合わせた。
- `firmware/tools/` と `firmware/scripts/` は設定検証、NVS 投入、ビルド時刻、OTA 補助を翻案した。CI も同じ構成を参考にしている。
