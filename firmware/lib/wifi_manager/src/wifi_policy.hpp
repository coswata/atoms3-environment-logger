#pragma once

// 切断判定と再接続間隔の純粋な判定部分。Arduino に依存しないため
// ホストで実挙動テストできる。配線は wifi_manager.cpp にある。

#include <cstdint>

namespace wifi_manager
{
    // この時間を超えて続いた切断だけを本当の切断とみなす。状態の瞬断や
    // 送信中の揺らぎで再接続を始めないための猶予。
    constexpr uint32_t kDisconnectGraceMs = 3000;
    constexpr uint32_t kFirstRetryWaitMs = 30000;  // 全ネットワーク失敗後の最初の待ち
    constexpr uint32_t kMaxRetryWaitMs = 120000;   // 待ちの上限

    struct DisconnectTracker
    {
        bool pending = false;
        uint32_t since = 0;

        // 切断が猶予を超えて続いているときだけ true。接続が戻れば数え直す。
        bool tripped(bool connected, uint32_t now)
        {
            if (connected)
            {
                pending = false;
                return false;
            }
            if (!pending)
            {
                pending = true;
                since = now;
                return false;
            }
            return static_cast<int32_t>(now - since) >= static_cast<int32_t>(kDisconnectGraceMs);
        }

        void reset() { pending = false; }
    };

    // 全ネットワークを試し終えた回数（1回以上）に応じた待ち時間。
    // 30秒から倍々にし、最大120秒で頭打ちにする。
    inline uint32_t retryWaitMs(unsigned failedCycles)
    {
        uint32_t wait = kFirstRetryWaitMs;
        for (unsigned i = 1; i < failedCycles && wait < kMaxRetryWaitMs; ++i)
        {
            wait *= 2;
        }
        return wait > kMaxRetryWaitMs ? kMaxRetryWaitMs : wait;
    }
}
