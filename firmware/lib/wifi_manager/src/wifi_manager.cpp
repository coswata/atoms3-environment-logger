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
        if (!online_) {
            online_ = true;
            ++generation_;
            Serial.println("Wi-Fi 接続完了");
        }
        return true;
    }
    if (online_) {
        online_ = connecting_ = false;
        next_ = wait_ = 0;
    }
    if (millis() - start_ < wait_) return false;
    start_ = millis();
    if (connecting_) {
        WiFi.disconnect();
        connecting_ = false;
        if (++next_ == count_) {
            next_ = 0;
            wait_ = 30000;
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
