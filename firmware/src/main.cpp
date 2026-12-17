#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <device_config.hpp>
#include <wifi_manager.hpp>
#include <ota_manager.hpp>
#include <upload_client.hpp>
#include "sensors.hpp"

namespace {
constexpr uint32_t sendIntervalMs = 10000;
constexpr uint32_t displayIntervalMs = 2000;
constexpr int yellowPpm = 1000, redPpm = 1500;

device_config::Config config;
wifi_manager::WifiManager wifi;
ota_manager::OtaManager ota;
bool configured = false;

void uploadTask(void *) {
    uint32_t next = millis() + sendIntervalMs;
    for (;;) {
        if (static_cast<int32_t>(millis() - next) >= 0) {
            if (WiFi.status() == WL_CONNECTED && !upload_client::send(config, sensors::latest))
                Serial.println("送信または時刻同期に失敗しました");
            // 処理中に過ぎた周期は欠測とし、まとめて送らない。
            do { next += sendIntervalMs; } while (static_cast<int32_t>(millis() - next) >= 0);
        }
        delay(10);
    }
}

void display(bool online) {
    auto s = sensors::latest();
    const int ppm = s.scd.third;
    const uint16_t bg = ppm == readings::missing ? 0xbdf7 :
                        ppm >= redPpm ? 0xf986 : ppm >= yellowPpm ? 0xffe0 : 0x47ea;
    auto &lcd = M5.Display;
    lcd.fillScreen(bg);
    lcd.setTextColor(0x0000, bg);
    lcd.setTextSize(1);
    lcd.setCursor(3, 2);
    lcd.print(!configured ? "NVS CONFIG ERROR" : online ? "Wi-Fi OK" : "Wi-Fi offline");
    auto row = [&](int y, const char *label, int value, const char *unit, bool scaled) {
        lcd.setCursor(3, y);
        lcd.setTextSize(1);
        lcd.print(label);
        lcd.setCursor(43, y);
        lcd.setTextSize(2);
        if (value == readings::missing) lcd.print("--");
        else if (scaled) lcd.printf("%.1f", value / 100.0);
        else lcd.print(value);
        lcd.setTextSize(1);
        lcd.setCursor(106, y + 6);
        lcd.print(unit);
    };
    row(16, "CO2", ppm, "ppm", false);
    row(38, "eCO2", s.iaq.second, "ppm", false);
    row(60, "TVOC", s.iaq.first, "ppb", false);
    row(82, "TEMP", s.sht.first, "C", true);
    row(104, "RH", s.sht.second, "%", true);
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
