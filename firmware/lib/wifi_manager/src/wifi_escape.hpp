#pragma once

// 送信失敗時の回線見直し（脱出）と、失敗した回線の回避の純粋な判定部分。
// Arduino に依存しないためホストで実挙動テストできる。配線は main.cpp
// （送信タスクと見直しの実行）と wifi_manager.cpp（接続の試行）にある。
//
// 考え方は撮影用端末 timercamS3R の docs/wifi-multi-ssid.md 方針9
// （接続できているのに送れない回線からの脱出）と方針11（失敗した
// 回線の回避）に合わせる。本機向けの調整は定数のコメントに書いた。

#include <cstdint>

namespace wifi_manager
{
    // 送信（転送段階）の連続失敗がこの回数続いたら回線を見直す。
    // 本機は10秒周期で送るため約1分に相当する。timercam は単発撮影の
    // サイクル単位で即見直すが、常時周期送信の本機では単発の揺らぎで
    // 見直しが暴走しないよう、連続失敗で数える形に調整した。
    constexpr unsigned kSendFailuresBeforeReview = 6;
    // 到達できる回線が無い見直しがこの回数続いたら再起動へ格上げする。
    constexpr unsigned kFailedReviewsBeforeReboot = 3;
    // 失敗した回線を後回しにする期間。timercam は24時間だが、本機は
    // 候補が最大3つしかなく、本命がサーバーへの唯一の経路になる環境も
    // あるため30分に短縮した。後回しは「最後の手段としては試す」扱いで、
    // 回避だけで接続先が全滅することはない（reviewOrder 参照）。
    constexpr int64_t kAvoidWindowSec = 1800;
    constexpr int kMaxAvoidNetworks = 3;
    constexpr uint32_t kAvoidMagic = 0x41564F31; // "AVO1"

    // 連続失敗の数えと、見直しの発動・再起動への格上げの判定。
    struct SendFailureTracker
    {
        unsigned consecutive = 0;
        unsigned failedReviews = 0;

        // 送信失敗を1回記録する。見直しを始めるべきときだけ true。
        // 発動したら数え直し、次の見直しはまた連続失敗が貯まってから。
        bool noteFailure()
        {
            if (++consecutive >= kSendFailuresBeforeReview)
            {
                consecutive = 0;
                return true;
            }
            return false;
        }

        // 到達できる回線が無いまま見直しが終わった。
        void noteReviewFailed() { ++failedReviews; }

        // 到達できる回線を採用できた。見直し自体は成功として数え直す。
        void noteReviewAdopted() { failedReviews = 0; }

        // 実際の送信が成功した。全て数え直す。
        void noteSuccess()
        {
            consecutive = 0;
            failedReviews = 0;
        }

        bool rebootDue() const { return failedReviews >= kFailedReviewsBeforeReboot; }
    };

    // 失敗した回線の記録（方針11）。RTC メモリに置き、再起動をまたいで
    // 保持する。記録するのは「最後に失敗した時刻」と「失敗回数」の事実
    // だけ。端末時計が合っていない間（clockTrusted でない間）は記録も
    // 判定もしない。
    struct Avoidance
    {
        struct Record
        {
            int64_t lastFailEpoch = 0;
            unsigned count = 0;
        };

        uint32_t magic = 0;
        Record records[kMaxAvoidNetworks];

        // RTC メモリの初期化確認。電源投入直後の未初期化を弾く。
        void ensureInit()
        {
            if (magic == kAvoidMagic) return;
            for (auto &record : records) record = Record{};
            magic = kAvoidMagic;
        }

        void noteFailure(int index, int64_t nowEpoch, bool clockTrusted)
        {
            if (!clockTrusted || index < 0 || index >= kMaxAvoidNetworks) return;
            records[index].lastFailEpoch = nowEpoch;
            ++records[index].count;
        }

        bool avoided(int index, int64_t nowEpoch, bool clockTrusted) const
        {
            if (!clockTrusted || index < 0 || index >= kMaxAvoidNetworks) return false;
            const Record &record = records[index];
            if (!record.count || record.lastFailEpoch <= 0) return false;
            const int64_t elapsed = nowEpoch - record.lastFailEpoch;
            return elapsed >= 0 && elapsed < kAvoidWindowSec;
        }

        // その回線で送信まで成功したら記録を解除する。
        void noteSuccess(int index)
        {
            if (index < 0 || index >= kMaxAvoidNetworks) return;
            records[index] = Record{};
        }
    };

    // 見直しで試す順序を out に書いて件数を返す。現在の回線以外を
    // 優先順に（回避中でないものを先、回避中を後）試し、現在の回線は
    // 最後に試す（回復している可能性もあるため）。現在の回線が不明
    // （current が範囲外）なら全候補を優先順に試す。
    inline int reviewOrder(int current, const bool avoided[], int count, int out[])
    {
        int n = 0;
        for (int i = 0; i < count; ++i)
            if (i != current && !avoided[i]) out[n++] = i;
        for (int i = 0; i < count; ++i)
            if (i != current && avoided[i]) out[n++] = i;
        if (current >= 0 && current < count) out[n++] = current;
        return n;
    }
}
