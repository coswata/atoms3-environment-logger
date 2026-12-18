#pragma once

// 送信失敗の継続を数え、状態ダンプの間隔を決める純粋な判定部分。
// Arduino に依存しないためホストで実挙動テストできる。実際のシリアル
// 出力は main.cpp の送信タスクにある。

#include <cstdint>

namespace upload_client
{
    // 失敗が続く間、この間隔で Wi-Fi 状態一式をダンプする。
    constexpr uint32_t kFailureDumpIntervalMs = 60000;

    struct FailureLog
    {
        unsigned consecutive = 0;
        uint32_t lastDumpMs = 0;

        // 失敗を1回記録する。状態ダンプを出すべきときだけ true。
        // 最初の失敗では常に出し、以後は間隔が空いたときだけ出す。
        bool noteFailure(uint32_t now)
        {
            ++consecutive;
            if (consecutive == 1 ||
                static_cast<int32_t>(now - lastDumpMs) >=
                    static_cast<int32_t>(kFailureDumpIntervalMs))
            {
                lastDumpMs = now;
                return true;
            }
            return false;
        }

        // 成功を記録する。直前までの連続失敗回数を返す（0なら失敗は無かった）。
        unsigned noteSuccess()
        {
            const unsigned ended = consecutive;
            consecutive = 0;
            return ended;
        }
    };
}
