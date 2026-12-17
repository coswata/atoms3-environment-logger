#pragma once
#include <Arduino.h>

namespace wifi_manager {
class WifiManager {
public:
    static constexpr int kMaxNetworks = 3;
    void setNetworks(const String ssids[], const String passwords[], int count);
    // loop から繰り返し呼ぶ。接続待ちでも直ちに戻る。
    bool connectOrdered();
    uint32_t connectionGeneration() const { return generation_; }

private:
    String ssids_[kMaxNetworks], passwords_[kMaxNetworks];
    int count_ = 0, next_ = 0;
    bool online_ = false, connecting_ = false;
    uint32_t generation_ = 0, start_ = 0, wait_ = 0;
};
}
