#pragma once

// I2C バス復帰の発動判定。Arduino に依存しないためホストで実挙動
// テストできる。実際のバス操作は sensors.cpp にある。

#include <cstdint>

namespace i2c_recovery
{
    // 全センサーグループの失敗がこの周期数続いたらバス固着を疑う。
    constexpr int kFailureCycles = 3;
    // 復帰を試す最小間隔。これより短い間隔では繰り返さない。
    constexpr uint32_t kMinIntervalMs = 30000;

    struct Tracker
    {
        int failures = 0;
        uint32_t last = 0;
        bool tried = false;

        // 1周期ごとに、その周期で全グループが失敗したかを渡す。
        // 復帰を試すべきときだけ true を返す。
        bool note(bool allFailed, uint32_t now)
        {
            if (!allFailed)
            {
                failures = 0;
                return false;
            }
            if (failures < kFailureCycles) ++failures;
            if (failures < kFailureCycles) return false;
            if (tried && now - last < kMinIntervalMs) return false;
            tried = true;
            last = now;
            failures = 0;
            return true;
        }
    };
}
