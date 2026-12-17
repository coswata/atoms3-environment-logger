#pragma once
#include <Arduino.h>
#include "wifi_policy.hpp"

namespace wifi_manager {
class WifiManager {
public:
    static constexpr int kMaxNetworks = 3;
    void setNetworks(const String ssids[], const String passwords[], int count);
    // loop から繰り返し呼ぶ。接続待ちでも直ちに戻る。
    bool connectOrdered();
    // 送信タスクが送信の前後で呼ぶ。true の間は再接続を始めない。
    void setSendActive(bool active) { sendActive_ = active; }
    uint32_t connectionGeneration() const { return generation_; }

private:
    String ssids_[kMaxNetworks], passwords_[kMaxNetworks];
    int count_ = 0, next_ = 0;
    bool online_ = false, connecting_ = false, sendActive_ = false;
    unsigned failedCycles_ = 0;
    uint32_t generation_ = 0, start_ = 0, wait_ = 0;
    DisconnectTracker disconnect_;
};
}
