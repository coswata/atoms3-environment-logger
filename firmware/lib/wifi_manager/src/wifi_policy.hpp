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

    // 切断理由コード（ESP-IDF の wifi_err_reason_t）の短い説明。シリアル
    // ログで原因を切り分けるためだけに使い、未知のコードは「不明」とする。
    inline const char *disconnectReasonText(int reason)
    {
        switch (reason)
        {
        case 1: return "原因不明";
        case 2: return "認証の有効期限切れ";
        case 3: return "認証を残して離脱";
        case 4: return "関連付けの有効期限切れ";
        case 5: return "APの関連付け上限";
        case 6: return "未認証";
        case 7: return "未関連付け";
        case 8: return "関連付けを解いて離脱";
        case 9: return "関連付け前に未認証";
        case 14: return "MIC失敗";
        case 15: return "4ウェイハンドシェイク時間切れ";
        case 16: return "グループ鍵更新の時間切れ";
        case 17: return "4ウェイのIE不一致";
        case 18: return "グループ暗号が無効";
        case 19: return "ペアワイズ暗号が無効";
        case 20: return "AKMPが無効";
        case 21: return "RSN IEの版が未対応";
        case 22: return "RSN IEの能力が無効";
        case 23: return "802.1X認証失敗";
        case 24: return "暗号スイート拒否";
        case 200: return "ビーコン時間切れ";
        case 201: return "APが見つからない";
        case 202: return "認証失敗";
        case 203: return "関連付け失敗";
        case 204: return "ハンドシェイク時間切れ";
        case 205: return "接続失敗";
        case 206: return "APのTSFリセット";
        case 207: return "ローミング";
        default: return "不明";
        }
    }
}
