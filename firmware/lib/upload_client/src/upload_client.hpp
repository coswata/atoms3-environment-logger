#pragma once
#include <device_config.hpp>
#include <readings.hpp>

namespace upload_client {
// 送信の結果。Rejected はサーバーが恒常的に拒否した場合（400/409）で、
// 同じ本文を送り直しても受け付けられない。一時的な失敗は Failed。
enum class SendOutcome { Sent, Failed, Rejected };

// 現在の測定を送る（送信タスク専用）。時刻が未同期なら最初に時刻
// 合わせを試み、成功した時刻で本文を作る。401 で時刻を補正できた
// 場合は補正後の時刻で本文を作り直して1回だけ再送する。実際に
// 使った measuredAt を measuredAtOut へ返す（失敗時は呼び出し時点の
// 時刻）。バッファへ保持する際の測定時刻に使う。
SendOutcome sendCurrent(const device_config::Config &config,
                        const readings::Sample &sample, int64_t &measuredAtOut);
// バッファ済みの測定を送る。本文の measuredAt はレコードの値で固定し、
// 時刻補正で作り直さない。
SendOutcome sendRecord(const device_config::Config &config,
                       const readings::Sample &sample, int64_t measuredAt);
// 回線見直し用の到達確認。サーバーへ TLS 接続して少量の要求を書き、
// HTTP 応答が返れば到達できたとみなす（timercam 方針9の「接続＋
// 書き込みまでの確認」に相当）。時刻同期の状態には触れない。
bool probeReachable(const device_config::Config &config);
}
