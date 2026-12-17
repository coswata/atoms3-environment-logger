#pragma once
#include <device_config.hpp>
#include <readings.hpp>

namespace upload_client {
// 送信タスク専用。同期完了後に直近の測定を取得する。
bool send(const device_config::Config &config, readings::Sample (*latest)());
}
