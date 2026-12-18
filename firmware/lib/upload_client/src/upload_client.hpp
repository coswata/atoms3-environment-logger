#pragma once
#include <device_config.hpp>
#include <readings.hpp>

namespace upload_client {
// 送信タスク専用。同期完了後に直近の測定を取得する。
bool send(const device_config::Config &config, readings::Sample (*latest)());
// 回線見直し用の到達確認。サーバーへ TLS 接続して少量の要求を書き、
// HTTP 応答が返れば到達できたとみなす（timercam 方針9の「接続＋
// 書き込みまでの確認」に相当）。時刻同期の状態には触れない。
bool probeReachable(const device_config::Config &config);
}
