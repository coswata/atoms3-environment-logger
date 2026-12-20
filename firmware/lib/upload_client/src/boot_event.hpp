#pragma once
#include <cstdint>
#include <string>

namespace upload_client {
// 起動イベントの本文を作る純粋な変換部分。Arduino に依存しないため
// ホストで実挙動テストできる。リセット理由の説明文は端末側の固定文言
// （resetReasonText）で、引用符・バックスラッシュ・制御文字は含まない
// が、JSON の文字列として安全なように最小限のエスケープは行う。
inline std::string jsonEscape(const std::string &value) {
    std::string out;
    for (const char c : value) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                const char digits[] = "0123456789abcdef";
                out += "\\u00";
                out += digits[(c >> 4) & 15];
                out += digits[c & 15];
            } else {
                out += c;
            }
        }
    }
    return out;
}

inline std::string bootEventJson(int64_t occurredAt, int resetReason,
                                 const std::string &resetReasonText,
                                 const std::string &firmwareVersion) {
    return "{\"occurred_at\":" + std::to_string(occurredAt)
         + ",\"event_type\":\"boot\",\"detail\":{\"reset_reason\":"
         + std::to_string(resetReason) + ",\"reset_reason_text\":\""
         + jsonEscape(resetReasonText) + "\",\"firmware_version\":\""
         + jsonEscape(firmwareVersion) + "\"}}";
}
}
