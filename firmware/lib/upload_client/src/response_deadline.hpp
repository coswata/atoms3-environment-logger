#pragma once
#include <cstdint>

namespace upload_client {
// 接続前から同じ期限を使う。少量ずつ受信し続けても延長しない。
inline bool expired(uint32_t now, uint32_t start, uint32_t lastProgress) {
    return now - start >= 9000 || now - lastProgress >= 3000;
}
}
