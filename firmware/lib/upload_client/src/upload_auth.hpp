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

inline std::string canonical(const std::string &device, const std::string &timestamp,
                             const std::string &nonce, size_t length, const std::string &hash) {
    return "environment-readings-v1\nPOST\nreadings\n" + device + "\n" + timestamp + "\n"
         + nonce + "\n" + std::to_string(length) + "\n" + hash + "\n";
}
}
