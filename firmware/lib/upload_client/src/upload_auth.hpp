#pragma once
#include <cstdint>
#include <string>

namespace upload_auth {
constexpr char deviceHeader[] = "X-Device-Id";
constexpr char timestampHeader[] = "X-Request-Timestamp";
constexpr char nonceHeader[] = "X-Request-Nonce";
constexpr char signatureHeader[] = "X-Request-Signature";

inline std::string hexLower(const uint8_t *bytes, size_t size) {
    const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(2 * size);
    for (size_t i = 0; i < size; ++i) {
        out += digits[bytes[i] >> 4];
        out += digits[bytes[i] & 15];
    }
    return out;
}

// 署名の正規化文字列。リソースごとに第1行のタグと第3行を変える
// （readings: environment-readings-v1、events: environment-events-v1）。
// リソースを混ぜた署名の使い回しはできない。
inline std::string canonicalFor(const std::string &resource, const std::string &device,
                                const std::string &timestamp, const std::string &nonce,
                                size_t length, const std::string &hash) {
    return "environment-" + resource + "-v1\nPOST\n" + resource + "\n" + device + "\n"
         + timestamp + "\n" + nonce + "\n" + std::to_string(length) + "\n" + hash + "\n";
}

inline std::string canonical(const std::string &device, const std::string &timestamp,
                             const std::string &nonce, size_t length, const std::string &hash) {
    return canonicalFor("readings", device, timestamp, nonce, length, hash);
}

// 測定の送信先パスから、同じディレクトリの別ファイルへのパスを作る
// （srv_path の末尾のファイル名だけを差し替える）。
inline std::string siblingPath(const std::string &readingsPath, const std::string &fileName) {
    const auto slash = readingsPath.find_last_of('/');
    return (slash == std::string::npos ? std::string() : readingsPath.substr(0, slash + 1))
         + fileName;
}

inline std::string eventsPath(const std::string &readingsPath) {
    return siblingPath(readingsPath, "events.php");
}

inline std::string baselinePath(const std::string &readingsPath) {
    return siblingPath(readingsPath, "baseline.php");
}
}
