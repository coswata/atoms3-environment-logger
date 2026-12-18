#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <esp_system.h>
#include <cstdio>
#include <cstring>
#include <device_config.hpp>
#include <display_color.hpp>
#include <failure_log.hpp>
#include <wifi_manager.hpp>
#include <ota_manager.hpp>
#include <upload_client.hpp>
#include "sensors.hpp"

namespace {
constexpr uint32_t sendIntervalMs = 10000;
constexpr uint32_t displayIntervalMs = 2000;
// 初版を 1.0.0 とし、接続系ログの追加で 1.1.0。
constexpr char kFirmwareVersion[] = "1.1.0";

device_config::Config config;
wifi_manager::WifiManager wifi;
ota_manager::OtaManager ota;
bool configured = false;

const char *resetReasonText(esp_reset_reason_t reason) {
    switch (reason) {
    case ESP_RST_POWERON: return "電源投入";
    case ESP_RST_EXT: return "外部リセット";
    case ESP_RST_SW: return "ソフトウェア";
    case ESP_RST_PANIC: return "パニック";
    case ESP_RST_INT_WDT: return "割り込みウォッチドッグ";
    case ESP_RST_TASK_WDT: return "タスクウォッチドッグ";
    case ESP_RST_WDT: return "その他ウォッチドッグ";
    case ESP_RST_DEEPSLEEP: return "ディープスリープ復帰";
    case ESP_RST_BROWNOUT: return "電圧低下";
    case ESP_RST_SDIO: return "SDIO";
    default: return "不明";
    }
}

// 送信失敗のたびに付ける短い Wi-Fi 状態（接続中かどうか・SSID・IP・RSSI）。
void printWifiStateShort() {
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf(" Wi-Fi: 接続中 SSID=%s IP=%s RSSI=%d dBm\n",
                      WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                      WiFi.RSSI());
    } else {
        Serial.printf(" Wi-Fi: 未接続（状態コード=%d）\n",
                      static_cast<int>(WiFi.status()));
    }
}

// 失敗が続く間に定期的に出す Wi-Fi 状態一式。
void printWifiStateFull(unsigned consecutive) {
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[状態] Wi-Fi: 接続中 SSID=%s BSSID=%s IP=%s RSSI=%d dBm "
                      "ch=%d 連続失敗=%u回\n",
                      WiFi.SSID().c_str(), WiFi.BSSIDstr().c_str(),
                      WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                      WiFi.channel(), consecutive);
    } else {
        Serial.printf("[状態] Wi-Fi: 未接続（状態コード=%d）連続失敗=%u回 "
                      "直近の切断理由=%d（%s）\n",
                      static_cast<int>(WiFi.status()), consecutive,
                      wifi.lastDisconnectReason(),
                      wifi_manager::disconnectReasonText(wifi.lastDisconnectReason()));
    }
}

void uploadTask(void *) {
    upload_client::FailureLog failureLog;
    uint32_t next = millis() + sendIntervalMs;
    for (;;) {
        if (static_cast<int32_t>(millis() - next) >= 0) {
            bool sent = false;
            if (WiFi.status() == WL_CONNECTED) {
                // 送信の最中は Wi-Fi の再接続を始めない。
                wifi.setSendActive(true);
                sent = upload_client::send(config, sensors::latest);
                wifi.setSendActive(false);
            }
            if (sent) {
                const unsigned ended = failureLog.noteSuccess();
                if (ended)
                    Serial.printf("[送信] 復帰しました（連続失敗 %u 回で終了）\n", ended);
            } else {
                const bool dump = failureLog.noteFailure(millis());
                Serial.printf("[送信] 失敗しました（連続 %u 回）",
                              failureLog.consecutive);
                printWifiStateShort();
                if (dump) printWifiStateFull(failureLog.consecutive);
            }
            // 処理中に過ぎた周期は欠測とし、まとめて送らない。
            do { next += sendIntervalMs; } while (static_cast<int32_t>(millis() - next) >= 0);
        }
        delay(10);
    }
}

void display(bool online) {
    auto s = sensors::latest();
    const int ppm = s.scd.third;
    // 背景は現行スケッチと同じ CO2 グラデーション。欠測時は灰色。
    const uint16_t bg = ppm == readings::missing ? 0xbdf7 : display_color::co2Color565(ppm);
    auto &lcd = M5.Display;
    static uint16_t previousBg = 0;
    static const char *previousStatus = nullptr;
    static char previous[5][12] = {};
    const bool full = !previousStatus || previousBg != bg;
    if (full) {
        lcd.fillScreen(bg);
        lcd.setTextColor(0x0000, bg);
        previousBg = bg;
    }
    const char *status = !configured ? "NVS CONFIG ERROR" : online ? "Wi-Fi OK" : "Wi-Fi offline";
    if (full || strcmp(status, previousStatus) != 0) {
        if (!full) lcd.fillRect(0, 0, lcd.width(), 16, bg);
        lcd.setTextSize(1);
        lcd.setCursor(3, 2);
        lcd.print(status);
        previousStatus = status;
    }
    auto row = [&](int i, const char *label, int value, const char *unit, bool scaled) {
        char text[sizeof(previous[i])];
        if (value == readings::missing) strcpy(text, "--");
        else if (scaled) snprintf(text, sizeof(text), "%.1f", value / 100.0);
        else snprintf(text, sizeof(text), "%d", value);
        if (!full && strcmp(text, previous[i]) == 0) return;
        strcpy(previous[i], text);

        const int y = 16 + i * 22;
        if (full) {
            lcd.setTextSize(1);
            lcd.setCursor(3, y);
            lcd.print(label);
            lcd.setCursor(106, y + 6);
            lcd.print(unit);
        } else {
            // 桁が減っても残らないよう、単位の手前まで消す。
            lcd.fillRect(43, y, 106 - 43, 22, bg);
        }
        lcd.setCursor(43, y);
        lcd.setTextSize(2);
        lcd.print(text);
    };
    row(0, "CO2", ppm, "ppm", false);
    row(1, "eCO2", s.iaq.second, "ppm", false);
    row(2, "TVOC", s.iaq.first, "ppb", false);
    row(3, "TEMP", s.sht.first, "C", true);
    row(4, "RH", s.sht.second, "%", true);
}
}

void setup() {
    Serial.begin(115200);
    const esp_reset_reason_t reason = esp_reset_reason();
    Serial.printf("[起動] ファームウェア %s リセット理由=%d（%s）\n",
                  kFirmwareVersion, static_cast<int>(reason), resetReasonText(reason));
    auto cfg = M5.config();
    cfg.external_display_value = 0;
    cfg.internal_imu = false;
    cfg.internal_rtc = false;
    M5.begin(cfg);
    if (xTaskCreate(sensors::run, "sensors", 6144, nullptr, 2, nullptr) != pdPASS)
        Serial.println("センサータスクを開始できません");
    configured = device_config::load(config);
    if (!configured) {
        Serial.println("NVS 設定エラー。表示のみ動作します");
        return;
    }
    wifi.setNetworks(config.wifi_ssids, config.wifi_passwords, config.wifi_count);
    Serial.print("[Wi-Fi] 接続先SSIDの順序:");
    for (int i = 0; i < config.wifi_count; ++i)
        Serial.printf(" %d=%s", i + 1, config.wifi_ssids[i].c_str());
    Serial.println();
    ota.setCredentials(config.ota_hostname, config.ota_password);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    wifi.attachEvents();
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(false);
    if (xTaskCreate(uploadTask, "upload", 12288, nullptr, 1, nullptr) != pdPASS)
        Serial.println("送信タスクを開始できません");
}

void loop() {
    static uint32_t generation = 0;
    static uint32_t lastDisplay = millis() - displayIntervalMs;
    const bool online = configured && wifi.connectOrdered();
    if (online) {
        if (generation != wifi.connectionGeneration()) {
            generation = wifi.connectionGeneration();
            if (ota.started()) ota.refresh();
            else ota.begin();
        }
        ota.handle();
    }
    if (millis() - lastDisplay >= displayIntervalMs) {
        lastDisplay = millis();
        display(online);
    }
    delay(1);
}
