#include "wifi_manager.hpp"
#include <WiFi.h>

namespace wifi_manager {
void WifiManager::setNetworks(const String ssids[], const String passwords[], int count) {
    count_ = constrain(count, 0, kMaxNetworks);
    for (int i = 0; i < count_; ++i) {
        ssids_[i] = ssids[i];
        passwords_[i] = passwords[i];
    }
}

bool WifiManager::connectOrdered() {
    if (!count_) return false;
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
        WiFi.disconnect();
        connecting_ = false;
        if (++next_ == count_) {
            next_ = 0;
            wait_ = retryWaitMs(++failedCycles_);
        } else {
            wait_ = 100;
        }
    } else {
        WiFi.begin(ssids_[next_].c_str(), passwords_[next_].c_str());
        connecting_ = true;
        wait_ = 10000;
    }
    return false;
}
}
