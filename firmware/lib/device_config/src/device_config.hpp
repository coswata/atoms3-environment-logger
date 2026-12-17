#pragma once

#include <Arduino.h>

#include <cstdint>

// 端末固有の設定（端末ID・OTA・WiFi・接続先・CA・HMAC鍵）を NVS から読む
// ライブラリ。スキーマと投入手順は docs/provisioning.md を参照。PC 側の
// 投入ツール（tools/device_settings.py / tools/provision_nvs.py）とキー名・
// 検証規則を揃えてある。秘密値と実環境値はコードへ置かない。
namespace device_config
{
    struct Config
    {
        String name; // 端末ID
        String ota_hostname;
        String ota_password;
        // WiFi は優先順に最大3組（wifi1 のみ必須、wifi2 / wifi3 は任意のペア）。
        static const int kMaxWifiNetworks = 3;
        String wifi_ssids[kMaxWifiNetworks];
        String wifi_passwords[kMaxWifiNetworks];
        int wifi_count = 0;
        // 接続先。ポートは暗黙既定を使わず投入時に明示する。
        String server_host;
        int server_port = 0;
        String server_path;
        String server_ca_pem; // ルートCA（現行＋次期の連結複数ルート可）
        uint8_t hmac_key[32] = {0};
        String ntp_host; // 空なら既定の NTP プール
        bool ntp_enabled = true;
    };

    // NVS（名前空間 "device"）から読み、検証する。
    // 必須キーの不足や形式不正があれば、キー名だけをシリアルに出して
    // false を返す。秘密情報の値そのものは出力しない。
    bool load(Config &config);
}
