#include "reboot_guard.hpp"
#include <Arduino.h>
#include <time.h>

namespace reboot_guard
{
    namespace
    {
        constexpr uint32_t kMagic = 0x52474231; // "RGB1"
        RTC_DATA_ATTR RebootGuard guard;
        RTC_DATA_ATTR uint32_t guardMagic = 0;
    }

    // 上限の範囲内なら理由を出して再起動する。上限に達していたら
    // 見送って false を返す（呼び出し側は欠測のまま続ける）。
    bool requestReboot(const char *reason)
    {
        if (guardMagic != kMagic)
        {
            guard = RebootGuard{};
            guardMagic = kMagic;
        }
        const int64_t now = static_cast<int64_t>(time(nullptr));
        if (!guard.allow(now))
        {
            Serial.printf("[見張り] 再起動は上限（1時間に %u 回）に達したため見送ります 理由=%s\n",
                          kMaxReboots, reason);
            return false;
        }
        Serial.printf("[見張り] 再起動します 理由=%s（この1時間で %u 回目）\n",
                      reason, guard.count);
        Serial.flush();
        delay(100);
        ESP.restart();
        return true;
    }
}
