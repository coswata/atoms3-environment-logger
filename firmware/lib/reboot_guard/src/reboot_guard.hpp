#pragma once

// 再起動への格上げの頻度上限を数える純粋な判定部分。Arduino に依存
// しないためホストで実挙動テストできる。RTC メモリ上の実体と
// ESP.restart() の呼び出しは reboot_guard.cpp にある。Wi-Fi の脱出と
// I2C のバス復帰の両方から、同じ上限を共有して使う。

#include <cstdint>

namespace reboot_guard
{
    // 1時間あたりの再起動の上限。これを超える再起動は見送る。
    constexpr unsigned kMaxReboots = 3;
    constexpr int64_t kWindowSec = 3600;

    struct RebootGuard
    {
        int64_t windowStart = 0;
        unsigned count = 0;

        // 再起動してよければ true を返し、その分を記録する。
        // 窓（1時間）が過ぎていれば数え直す。時計が巻き戻った場合も
        // 数え直しとして扱い、判定が固まらないようにする。
        bool allow(int64_t nowEpoch)
        {
            if (windowStart == 0 || nowEpoch < windowStart ||
                nowEpoch - windowStart >= kWindowSec)
            {
                windowStart = nowEpoch;
                count = 0;
            }
            if (count >= kMaxReboots) return false;
            ++count;
            return true;
        }
    };

    // 上限の範囲内なら理由を出して再起動する（戻らない）。上限に
    // 達していたら見送って false を返す。実装は reboot_guard.cpp。
    bool requestReboot(const char *reason);
}
