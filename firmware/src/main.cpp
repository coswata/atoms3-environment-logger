#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <device_config.hpp>
#include <display_color.hpp>
#include <wifi_manager.hpp>
#include <ota_manager.hpp>
#include <upload_client.hpp>
#include "sensors.hpp"

namespace {
constexpr uint32_t sendIntervalMs = 10000;
constexpr uint32_t displayIntervalMs = 2000;

device_config::Config config;
wifi_manager::WifiManager wifi;
ota_manager::OtaManager ota;
bool configured = false;

void uploadTask(void *) {
    uint32_t next = millis() + sendIntervalMs;
    for (;;) {
        if (static_cast<int32_t>(millis() - next) >= 0) {
            if (WiFi.status() == WL_CONNECTED) {
                // 送信の最中は Wi-Fi の再接続を始めない。
                wifi.setSendActive(true);
                const bool sent = upload_client::send(config, sensors::latest);
                wifi.setSendActive(false);
                if (!sent) Serial.println("送信または時刻同期に失敗しました");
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
    ota.setCredentials(config.ota_hostname, config.ota_password);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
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
