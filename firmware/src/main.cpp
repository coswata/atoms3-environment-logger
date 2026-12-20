#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <esp_system.h>
#include <cstdio>
#include <cstring>
#include "build_version.h"
#include <device_config.hpp>
#include <display_color.hpp>
#include <failure_log.hpp>
#include <send_buffer.hpp>
#include <esp_heap_caps.h>
#include <reboot_guard.hpp>
#include <time.h>
#include <wifi_escape.hpp>
#include <wifi_manager.hpp>
#include <ota_manager.hpp>
#include <pmk_cache.hpp>
#include <upload_client.hpp>
#include "sensors.hpp"

namespace {
constexpr uint32_t sendIntervalMs = 10000;
constexpr uint32_t displayIntervalMs = 2000;
// 初版を 1.0.0 とし、接続系ログの追加で 1.1.0、復旧の見張り
// （Wi-Fi 脱出と I2C 再起動への格上げ）の追加で 1.2.0、
// PMK キャッシュの無効化で 1.2.1、送信失敗時の SRAM バッファ
// 保持と再送の追加で 1.3.0、測定時刻の受け付け範囲の拡大
// （±600秒→±21600秒）に合わせた再送期限の見直しで 1.3.1、
// 起動イベントの記録と、SGP30 ベースラインのサーバー保存・
// 復元の追加で 1.4.0。
constexpr char kFirmwareVersion[] = "1.4.0";

int bootResetReason = 0;
device_config::Config config;
wifi_manager::WifiManager wifi;
wifi_manager::SendFailureTracker escapeTracker;
RTC_DATA_ATTR wifi_manager::Avoidance avoidanceState;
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
#ifdef ESP_RST_USB
    case ESP_RST_USB: return "USBリセット";
#endif
#ifdef ESP_RST_JTAG
    case ESP_RST_JTAG: return "JTAGリセット";
#endif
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

// 送信失敗が続いたときの回線の見直し（timercam 方針9の脱出）。
// 現在の回線以外を優先順に試し、サーバーへの到達まで確認できた
// 回線を採用する。現在の回線は最後に試す。どこも到達できなければ
// 接続できた回線（元の回線を優先）に留まり、見直しの失敗が続く
// 場合は再起動へ格上げする。
void performLineReview() {
    const int64_t now = static_cast<int64_t>(time(nullptr));
    const bool trusted = now >= BUILD_EPOCH_SECONDS;
    avoidanceState.ensureInit();
    const int current = wifi.connectedIndex();
    const int count = wifi.networkCount();
    bool avoidedFlags[wifi_manager::kMaxAvoidNetworks] = {};
    for (int i = 0; i < count; ++i)
        avoidedFlags[i] = avoidanceState.avoided(i, now, trusted);
    int order[wifi_manager::kMaxAvoidNetworks];
    const int n = wifi_manager::reviewOrder(current, avoidedFlags, count, order);
    Serial.printf("[Wi-Fi] 送信失敗が続いたため回線を見直します 現在=%s\n",
                  current >= 0 ? wifi.ssidAt(current).c_str() : "(なし)");
    wifi.beginReview();
    int adopted = -1;
    int fallback = -1;
    for (int k = 0; k < n; ++k) {
        const int index = order[k];
        if (!wifi.connectCandidate(index, 10000)) {
            avoidanceState.noteFailure(index, now, trusted);
            Serial.printf("[Wi-Fi] 回線の見直し: SSID=%s 接続できませんでした\n",
                          wifi.ssidAt(index).c_str());
            continue;
        }
        if (upload_client::probeReachable(config)) {
            adopted = index;
            break;
        }
        avoidanceState.noteFailure(index, now, trusted);
        Serial.printf("[Wi-Fi] 回線の見直し: SSID=%s サーバーへ届きませんでした\n",
                      wifi.ssidAt(index).c_str());
        // 到達はできなかったが接続はできた回線。元の回線を優先して控える。
        if (fallback < 0 || index == current) fallback = index;
    }
    if (adopted >= 0) {
        wifi.endReview(adopted);
        avoidanceState.noteSuccess(adopted);
        escapeTracker.noteReviewAdopted();
        Serial.printf("[Wi-Fi] 回線を見直しました SSID=%s\n",
                      wifi.ssidAt(adopted).c_str());
        return;
    }
    // 到達できる回線が無い。接続できた回線（元の回線を優先）に留まる。
    // サーバー側の障害で全回線が到達できないときに、回線を渡り歩き
    // 続けないため（timercam 方針9と同じ）。
    if (fallback >= 0 && wifi.connectedIndex() != fallback)
        wifi.connectCandidate(fallback, 10000);
    wifi.endReview(wifi.connectedIndex());
    escapeTracker.noteReviewFailed();
    Serial.printf("[Wi-Fi] 回線の見直し: サーバーへ届く回線がありませんでした"
                  "（見直しの失敗 %u 回）\n", escapeTracker.failedReviews);
    if (escapeTracker.rebootDue())
        reboot_guard::requestReboot("Wi-Fi送信失敗の継続");
}

void uploadTask(void *) {
    upload_client::FailureLog failureLog;
    // 送信失敗時の保持用リングバッファ（SRAM）。起動後の空きヒープを
    // 実測し、余裕がある場合だけ 128KB へ広げる。取れなければ 64KB、
    // それも取れなければ保持なし（従来どおり欠測）で動く。
    const size_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t largestBlock =
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t bufferBytes = 64 * 1024;
    if (freeHeap >= 320 * 1024 && largestBlock >= 192 * 1024) bufferBytes = 128 * 1024;
    auto *storage = static_cast<upload_client::BufferedRecord *>(
        heap_caps_malloc(bufferBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!storage && bufferBytes > 64 * 1024) {
        bufferBytes = 64 * 1024;
        storage = static_cast<upload_client::BufferedRecord *>(
            heap_caps_malloc(bufferBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    upload_client::SendBuffer sendBuffer(
        storage, storage ? bufferBytes / sizeof(upload_client::BufferedRecord) : 0);
    const unsigned bufferTenthsHours =
        static_cast<unsigned>(sendBuffer.capacity()) * sendIntervalMs / 360000;
    Serial.printf("[バッファ] 空きヒープ=%u 最大ブロック=%u 容量=%u件（約%u.%u時間分）\n",
                  static_cast<unsigned>(freeHeap), static_cast<unsigned>(largestBlock),
                  static_cast<unsigned>(sendBuffer.capacity()),
                  bufferTenthsHours / 10, bufferTenthsHours % 10);
    uint32_t next = millis() + sendIntervalMs;
    uint32_t lastResendMs = 0;
    uint32_t resendWaitUntilMs = 0;
    // 起動イベント: 送れるまで30秒間隔で試し、成功か恒常的な拒否で終える。
    bool bootEventDone = false;
    uint32_t nextBootEventMs = 0;
    // SGP30 ベースラインの復元: 起動後にサーバーから取得して適用する。
    // 取得できない場合は復元なしで通常どおり動き、測定送信は妨げない。
    int baselineRestorePhase = 0; // 0=取得前、1=適用待ち、2=完了
    uint16_t restoreEco2 = 0, restoreTvoc = 0;
    uint32_t nextBaselineRestoreMs = 0;
    uint32_t restoreRequestedMs = 0;
    // SGP30 ベースラインの送信: 初回は起動から約15分後、その後は
    // 1時間ごとに現在値を送る。保存するかはサーバー側が判定する。
    uint32_t nextBaselineSendMs = millis() + 15 * 60 * 1000;
    bool baselineReadPending = false;
    uint32_t baselineReadSinceMs = 0;
    for (;;) {
        const uint32_t nowMs = millis();
        if (static_cast<int32_t>(nowMs - next) >= 0) {
            const auto sample = sensors::latest();
            int64_t measuredAt = time(nullptr);
            bool sent = false;
            bool rejected = false;
            if (WiFi.status() == WL_CONNECTED) {
                // 送信の最中は Wi-Fi の再接続を始めない。
                wifi.setSendActive(true);
                const auto outcome = upload_client::sendCurrent(config, sample, measuredAt);
                wifi.setSendActive(false);
                sent = outcome == upload_client::SendOutcome::Sent;
                rejected = outcome == upload_client::SendOutcome::Rejected;
            }
            if (sent) {
                const unsigned ended = failureLog.noteSuccess();
                escapeTracker.noteSuccess();
                if (ended)
                    Serial.printf("[送信] 復帰しました（連続失敗 %u 回で終了）\n", ended);
                const unsigned dropped = sendBuffer.takeDropped();
                if (dropped)
                    Serial.printf("[バッファ] 捨てた測定 %u 件（累計 %u 件）\n",
                                  dropped, sendBuffer.droppedTotal());
            } else {
                if (rejected) {
                    // サーバーが恒常的に拒否した測定は、保持しても送れない。
                    sendBuffer.noteDiscarded();
                    Serial.println("[送信] サーバーに拒否されたため破棄しました");
                } else if (measuredAt >= BUILD_EPOCH_SECONDS) {
                    // 時刻が妥当な測定だけ保持する。同期前の時刻では
                    // サーバーに受け付けられないため保持しない。
                    sendBuffer.push(upload_client::packRecord(sample, measuredAt));
                    Serial.printf("[バッファ] 送信失敗のため保持しました（保持中 %u 件）\n",
                                  static_cast<unsigned>(sendBuffer.size()));
                }
                const bool wasConnected = WiFi.status() == WL_CONNECTED;
                const bool dump = failureLog.noteFailure(millis());
                Serial.printf("[送信] 失敗しました（連続 %u 回）",
                              failureLog.consecutive);
                printWifiStateShort();
                if (dump) printWifiStateFull(failureLog.consecutive);
                // 接続できているのに送れない場合だけ、回線の見直しを
                // 数える。切断中は通常の再接続（connectOrdered）の領分。
                if (wasConnected && escapeTracker.noteFailure())
                    performLineReview();
            }
            // 処理中に過ぎた周期は欠測とし、まとめて送らない。
            do { next += sendIntervalMs; } while (static_cast<int32_t>(millis() - next) >= 0);
        }
        // 起動イベント。現在分の送信の合間に1回だけ送る。
        if (!bootEventDone && WiFi.status() == WL_CONNECTED
            && static_cast<int32_t>(nowMs - nextBootEventMs) >= 0) {
            wifi.setSendActive(true);
            const auto outcome = upload_client::sendBootEvent(
                config, bootResetReason,
                resetReasonText(static_cast<esp_reset_reason_t>(bootResetReason)),
                kFirmwareVersion);
            wifi.setSendActive(false);
            if (outcome == upload_client::SendOutcome::Sent) {
                bootEventDone = true;
                Serial.println("[起動] 起動イベントを送信しました");
            } else if (outcome == upload_client::SendOutcome::Rejected) {
                bootEventDone = true;
                Serial.println("[起動] 起動イベントがサーバーに拒否されたため送信を終えます");
            } else {
                nextBootEventMs = nowMs + 30000;
            }
        }
        // SGP30 ベースラインの復元（取得→適用の2段階）。
        if (baselineRestorePhase != 2 && WiFi.status() == WL_CONNECTED
            && static_cast<int32_t>(nowMs - nextBaselineRestoreMs) >= 0) {
            if (baselineRestorePhase == 0) {
                uint16_t eco2 = 0, tvoc = 0;
                int64_t savedAt = 0;
                wifi.setSendActive(true);
                const auto fetched = upload_client::fetchBaseline(config, eco2, tvoc, savedAt);
                wifi.setSendActive(false);
                if (fetched == upload_client::BaselineFetch::Got) {
                    restoreEco2 = eco2;
                    restoreTvoc = tvoc;
                    sensors::requestBaselineRestore(eco2, tvoc);
                    restoreRequestedMs = nowMs;
                    baselineRestorePhase = 1;
                    Serial.printf("[SGP30] 保存済みベースラインを取得しました（保存時刻=%lld）\n",
                                  static_cast<long long>(savedAt));
                } else if (fetched == upload_client::BaselineFetch::None) {
                    baselineRestorePhase = 2;
                    Serial.println("[SGP30] 保存済みベースラインはありませんでした");
                } else {
                    nextBaselineRestoreMs = nowMs + 30000;
                }
            } else if (sensors::baselineRestoreState() == 2) {
                baselineRestorePhase = 2;
                Serial.println("[SGP30] ベースラインを復元しました");
            } else if (sensors::baselineRestoreState() == 3
                       || nowMs - restoreRequestedMs >= 60000) {
                // 適用できなかった・応答が無かったら、少し置いて要求し直す。
                sensors::requestBaselineRestore(restoreEco2, restoreTvoc);
                restoreRequestedMs = nowMs;
                nextBaselineRestoreMs = nowMs + 30000;
            }
        }
        // SGP30 ベースラインの送信。センサー側へ現在値の読み取りを頼み、
        // 返ってきたらサーバーへ送る（保存の判定はサーバー側）。
        if (!baselineReadPending && WiFi.status() == WL_CONNECTED
            && static_cast<int32_t>(nowMs - nextBaselineSendMs) >= 0) {
            sensors::requestBaselineRead();
            baselineReadPending = true;
            baselineReadSinceMs = nowMs;
        }
        if (baselineReadPending) {
            uint16_t eco2 = 0, tvoc = 0;
            const int got = sensors::takeBaselineRead(eco2, tvoc);
            if (got > 0) {
                baselineReadPending = false;
                bool stored = false;
                wifi.setSendActive(true);
                const auto outcome = upload_client::sendBaseline(config, eco2, tvoc, stored);
                wifi.setSendActive(false);
                if (outcome == upload_client::SendOutcome::Sent) {
                    Serial.printf("[SGP30] ベースラインを送信しました（サーバー保存=%s）\n",
                                  stored ? "あり" : "なし（変化が小さい）");
                    nextBaselineSendMs = nowMs + 3600 * 1000;
                } else if (outcome == upload_client::SendOutcome::Rejected) {
                    nextBaselineSendMs = nowMs + 3600 * 1000;
                } else {
                    nextBaselineSendMs = nowMs + 60000;
                }
            } else if (got < 0 || nowMs - baselineReadSinceMs >= 10000) {
                // 現在値が取れなかったら、この回は見送る。
                baselineReadPending = false;
                nextBaselineSendMs = nowMs + 60000;
            }
        }
        // 滞留分の再送。現在分の送信を優先し、1秒に1件まで。一時的な
        // 失敗では少し間を空け、恒常的な拒否と期限切れは破棄して進む。
        if (!sendBuffer.empty() && WiFi.status() == WL_CONNECTED
            && static_cast<int32_t>(nowMs - resendWaitUntilMs) >= 0
            && nowMs - lastResendMs >= 1000) {
            lastResendMs = nowMs;
            const auto head = *sendBuffer.peek();
            if (upload_client::resendExpired(head, time(nullptr))) {
                sendBuffer.pop();
                sendBuffer.noteDiscarded();
                Serial.printf("[バッファ] 古すぎるため破棄しました（保持中 %u 件）\n",
                              static_cast<unsigned>(sendBuffer.size()));
            } else {
                wifi.setSendActive(true);
                const auto outcome = upload_client::sendRecord(
                    config, upload_client::unpackSample(head), head.measuredAt);
                wifi.setSendActive(false);
                if (outcome == upload_client::SendOutcome::Sent) {
                    sendBuffer.pop();
                    Serial.printf("[バッファ] 再送しました（保持中 %u 件）\n",
                                  static_cast<unsigned>(sendBuffer.size()));
                } else if (outcome == upload_client::SendOutcome::Rejected) {
                    sendBuffer.pop();
                    sendBuffer.noteDiscarded();
                    Serial.printf("[バッファ] サーバーに拒否されたため破棄しました（保持中 %u 件）\n",
                                  static_cast<unsigned>(sendBuffer.size()));
                } else {
                    resendWaitUntilMs = nowMs + 10000;
                }
            }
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
    bootResetReason = static_cast<int>(reason);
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
    const bool pmkDisabled = pmk_cache::applyDisable();
    Serial.printf("[起動] PMKキャッシュ無効化: %s（ファームウェア %s）\n",
                  pmkDisabled ? "有効" : "確認できませんでした", kFirmwareVersion);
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
