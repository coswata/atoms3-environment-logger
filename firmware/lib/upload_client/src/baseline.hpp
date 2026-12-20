#pragma once
#include <cstdint>
#include <string>

namespace upload_client {
// SGP30 ベースラインの保存・取得の本文と応答の解釈。Arduino に依存
// しない純粋な部分で、ホストで実挙動テストできる。保存するかどうかの
// 判定はサーバー側が行い、応答の stored で知らせる。取得の応答には
// 保存時刻（Unix 秒）が含まれ、古い値の配布はサーバー側で止める。
inline std::string baselineSaveJson(uint16_t eco2Code, uint16_t tvocCode) {
    return "{\"eco2_code\":" + std::to_string(eco2Code)
         + ",\"tvoc_code\":" + std::to_string(tvocCode) + "}";
}

// 取得要求は空のオブジェクト。本文の形で保存と区別する。
inline std::string baselineFetchJson() { return "{}"; }

// "key": の後に続く符号なし整数を取り出す。値の直前の空白は許す。
inline bool jsonUint(const std::string &json, const char *key, uint32_t &out) {
    const std::string pattern = std::string("\"") + key + "\"";
    auto pos = json.find(pattern);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') return false;
    uint64_t value = 0;
    while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
        value = value * 10 + static_cast<unsigned>(json[pos] - '0');
        if (value > 0xFFFFFFFFull) return false;
        ++pos;
    }
    out = static_cast<uint32_t>(value);
    return true;
}

enum class BaselineParse { Got, None, Invalid };

// 取得応答 {"ok":true,"baseline":{...}|null} の解釈。
inline BaselineParse parseBaselineResponse(const std::string &body, uint16_t &eco2Code,
                                           uint16_t &tvocCode, int64_t &savedAt) {
    const auto head = body.find("\"baseline\"");
    if (head == std::string::npos) return BaselineParse::Invalid;
    const auto colon = body.find(':', head + 10);
    if (colon == std::string::npos) return BaselineParse::Invalid;
    size_t pos = colon + 1;
    while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) ++pos;
    if (body.compare(pos, 4, "null") == 0) return BaselineParse::None;
    uint32_t eco2 = 0, tvoc = 0, saved = 0;
    if (!jsonUint(body, "eco2_code", eco2) || eco2 > 65535
        || !jsonUint(body, "tvoc_code", tvoc) || tvoc > 65535
        || !jsonUint(body, "saved_at", saved)) {
        return BaselineParse::Invalid;
    }
    eco2Code = static_cast<uint16_t>(eco2);
    tvocCode = static_cast<uint16_t>(tvoc);
    savedAt = static_cast<int64_t>(saved);
    return BaselineParse::Got;
}

// 保存応答 {"ok":true,"stored":true|false} の解釈。
inline bool parseStoredResponse(const std::string &body, bool &stored) {
    const auto head = body.find("\"stored\"");
    if (head == std::string::npos) return false;
    const auto colon = body.find(':', head + 8);
    if (colon == std::string::npos) return false;
    size_t pos = colon + 1;
    while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) ++pos;
    if (body.compare(pos, 4, "true") == 0) {
        stored = true;
        return true;
    }
    if (body.compare(pos, 5, "false") == 0) {
        stored = false;
        return true;
    }
    return false;
}
}
