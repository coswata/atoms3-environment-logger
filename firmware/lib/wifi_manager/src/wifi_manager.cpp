#include "wifi_manager.hpp"
#include <WiFi.h>
#include <pmk_cache.hpp>

namespace wifi_manager {
namespace {
// イベントハンドラから触れるのは単一の実体だけ（main.cpp の static な1つ）。
WifiManager *instance = nullptr;

void onWifiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
    switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        Serial.printf("[Wi-Fi] 接続完了 SSID=%s BSSID=%s IP=%s RSSI=%d dBm ch=%d\n",
                      WiFi.SSID().c_str(), WiFi.BSSIDstr().c_str(),
                      WiFi.localIP().toString().c_str(), WiFi.RSSI(), WiFi.channel());
        break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        const int reason = info.wifi_sta_disconnected.reason;
        if (instance) instance->noteDisconnect(reason);
        Serial.printf("[Wi-Fi] 切断されました 理由=%d（%s）\n",
                      reason, disconnectReasonText(reason));
        break;
    }
    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        Serial.println("[Wi-Fi] IPアドレスを失いました");
        break;
    default:
        break;
    }
}

// 接続試行の失敗時に、見えている AP を出す。切り分け専用で毎回は出さない。
void logVisibleAps() {
    const int found = WiFi.scanNetworks(false, true);
    if (found > 0) {
        Serial.printf("[Wi-Fi] 周辺のAP（%d件）:\n", found);
        for (int i = 0; i < found; ++i) {
            const String ssid = WiFi.SSID(i);
            Serial.printf("  AP: SSID=%s BSSID=%s ch=%d RSSI=%d dBm\n",
                          ssid.isEmpty() ? "(非表示)" : ssid.c_str(),
                          WiFi.BSSIDstr(i).c_str(), WiFi.channel(i), WiFi.RSSI(i));
        }
    } else if (found == 0) {
        Serial.println("[Wi-Fi] 周辺にAPは見えませんでした");
    } else {
        Serial.println("[Wi-Fi] APスキャンできませんでした");
    }
    if (found >= 0) WiFi.scanDelete();
}
}

void WifiManager::attachEvents() {
    if (eventsAttached_) return;
    eventsAttached_ = true;
    instance = this;
    WiFi.onEvent(onWifiEvent);
}

void WifiManager::setNetworks(const String ssids[], const String passwords[], int count) {
    count_ = constrain(count, 0, kMaxNetworks);
    for (int i = 0; i < count_; ++i) {
        ssids_[i] = ssids[i];
        passwords_[i] = passwords[i];
    }
}

int WifiManager::connectedIndex() const {
    if (WiFi.status() != WL_CONNECTED) return -1;
    const String ssid = WiFi.SSID();
    for (int i = 0; i < count_; ++i)
        if (ssids_[i] == ssid) return i;
    return -1;
}

bool WifiManager::connectCandidate(int index, uint32_t timeoutMs) {
    if (index < 0 || index >= count_) return false;
    WiFi.disconnect();
    pmk_cache::applyDisable();
    delay(100);
    Serial.printf("[Wi-Fi] 接続を試みます SSID=%s（%d/%d）\n",
                  ssids_[index].c_str(), index + 1, count_);
    WiFi.begin(ssids_[index].c_str(), passwords_[index].c_str());
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs)
        delay(50);
    return WiFi.status() == WL_CONNECTED;
}

void WifiManager::endReview(int connectedIndex) {
    reviewActive_ = false;
    connecting_ = false;
    if (connectedIndex >= 0) {
        // 見直しの結果つながっている回線を、通常の接続状態として
        // 引き継ぐ。回線が変わり得るため世代は進め、OTA を張り直す。
        disconnect_.reset();
        failedCycles_ = 0;
        online_ = true;
        ++generation_;
    } else {
        online_ = false;
        next_ = wait_ = start_ = 0;
    }
}

bool WifiManager::connectOrdered() {
    if (!count_) return false;
    // 回線見直しの間は送信タスクが接続を進める。こちらは状態を
    // 触らず、接続しているかどうかだけを返す。
    if (reviewActive_) return WiFi.status() == WL_CONNECTED;
    if (WiFi.status() == WL_CONNECTED) {
        disconnect_.reset();
        failedCycles_ = 0;
        connecting_ = false;
        if (!online_) {
            online_ = true;
            ++generation_;
            Serial.println("Wi-Fi 接続完了");
        }
        return true;
    }
    if (online_) {
        // 切断が猶予時間を超えて続いた場合だけ切断として扱う。送信中は
        // 猶予を超えていても再接続を始めず、送信が終わるまで待つ。
        if (sendActive_ || !disconnect_.tripped(false, millis())) return false;
        online_ = connecting_ = false;
        next_ = wait_ = start_ = 0;
    }
    if (sendActive_) return false;
    if (millis() - start_ < wait_) return false;
    start_ = millis();
    if (connecting_) {
        // 自分で切断する前に、失敗の理由コードを控える（切断イベントで
        // 上書きされるため）。
        const int reason = lastReason_;
        const String failedSsid = ssids_[next_];
        WiFi.disconnect();
        connecting_ = false;
        Serial.printf("[Wi-Fi] 接続に失敗しました SSID=%s 理由=%d（%s）\n",
                      failedSsid.c_str(), reason, disconnectReasonText(reason));
        logVisibleAps();
        if (++next_ == count_) {
            next_ = 0;
            wait_ = retryWaitMs(++failedCycles_);
            Serial.printf("[Wi-Fi] 全ての接続先で失敗しました。%lu 秒待って再試行します\n",
                          static_cast<unsigned long>(wait_ / 1000));
        } else {
            wait_ = 100;
        }
    } else {
        Serial.printf("[Wi-Fi] 接続を試みます SSID=%s（%d/%d）\n",
                      ssids_[next_].c_str(), next_ + 1, count_);
        pmk_cache::applyDisable();
        WiFi.begin(ssids_[next_].c_str(), passwords_[next_].c_str());
        connecting_ = true;
        wait_ = 10000;
    }
    return false;
}
}
