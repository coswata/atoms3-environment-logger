#include "upload_client.hpp"
#include "baseline.hpp"
#include "boot_event.hpp"
#include "build_version.h"
#include "response_deadline.hpp"
#include "time_sync.hpp"
#include "upload_auth.hpp"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <sys/time.h>
#include <time.h>
#include <strings.h>

namespace upload_client {
namespace {
using device_config::Config;
using time_sync::Clock;
bool synced = false;
time_sync::ConnectFailures failures;
Clock pendingClock = Clock::Current;

bool setClock(int64_t epoch, long usec = 0) {
    timeval tv = {};
    tv.tv_sec = static_cast<time_t>(epoch);
    tv.tv_usec = usec;
    return time_sync::dateAcceptable(epoch, BUILD_EPOCH_SECONDS)
        && static_cast<int64_t>(tv.tv_sec) == epoch && settimeofday(&tv, nullptr) == 0;
}

bool provisionalClock(const Config &config) {
    const char *host = config.ntp_host.isEmpty() ? "pool.ntp.org" : config.ntp_host.c_str();
    IPAddress address;
    WiFiUDP udp;
    if (!WiFi.hostByName(host, address) || !udp.begin(0)) return false;
    uint8_t packet[48] = {0x23};
    if (!udp.beginPacket(address, 123) || udp.write(packet, sizeof(packet)) != sizeof(packet)
        || !udp.endPacket()) return false;
    const uint32_t start = millis();
    while (millis() - start < 3000) {
        int size = udp.parsePacket();
        if (size > 0) {
            int64_t epoch;
            return udp.remoteIP() == address && udp.remotePort() == 123
                && udp.read(packet, sizeof(packet)) == sizeof(packet)
                && time_sync::parseNtpResponse(packet, sizeof(packet), epoch)
                && setClock(epoch);
        }
        delay(10);
    }
    return false;
}

bool addSignature(std::string &request, const Config &config, const std::string &body,
                  const char *resource) {
    using namespace upload_auth;
    uint8_t nonceBytes[16], digest[32], signature[32];
    esp_fill_random(nonceBytes, sizeof(nonceBytes));
    const auto nonce = hexLower(nonceBytes, sizeof(nonceBytes));
    const auto stamp = std::to_string(time(nullptr));
    if (mbedtls_sha256_ret(reinterpret_cast<const uint8_t *>(body.data()), body.size(),
                           digest, 0) != 0) return false;
    const auto message = canonicalFor(resource, config.name.c_str(), stamp, nonce,
                                      body.size(), hexLower(digest, sizeof(digest)));
    const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md || mbedtls_md_hmac(md, config.hmac_key, sizeof(config.hmac_key),
            reinterpret_cast<const uint8_t *>(message.data()), message.size(), signature) != 0)
        return false;
    auto header = [&](const char *key, const std::string &value) {
        request += key;
        request += ": " + value + "\r\n";
    };
    header(deviceHeader, config.name.c_str());
    header(timestampHeader, stamp);
    header(nonceHeader, nonce);
    header(signatureHeader, "v1=" + hexLower(signature, sizeof(signature)));
    header("Content-Type", "application/json");
    header("Content-Length", std::to_string(body.size()));
    return true;
}

struct Response {
    int status = 0;
    bool connectFailed = false;
    time_sync::Dates dates;

    bool applyDate() const {
        return dates.valid() && setClock(dates.latest);
    }
};

// チャンク形式の本文をほどく。失敗したら false。
bool dechunk(const std::string &raw, std::string &out) {
    size_t pos = 0;
    out.clear();
    for (;;) {
        const auto eol = raw.find("\r\n", pos);
        if (eol == std::string::npos) return false;
        std::string sizeText = raw.substr(pos, eol - pos);
        const auto semi = sizeText.find(';');
        if (semi != std::string::npos) sizeText.erase(semi);
        if (sizeText.empty()
            || sizeText.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            return false;
        const long size = strtol(sizeText.c_str(), nullptr, 16);
        pos = eol + 2;
        if (size == 0) return true;
        if (size < 0 || raw.size() - pos < static_cast<size_t>(size) + 2) return false;
        out.append(raw, pos, static_cast<size_t>(size));
        pos += static_cast<size_t>(size);
        if (raw.compare(pos, 2, "\r\n") != 0) return false;
        pos += 2;
        if (out.size() > 1024) return false;
    }
}

// ステータスと Date を使う。wantBody のときは本文も読む（ベースライン
// の応答用。本文は長さかチャンクで区切り、1KB までに限る）。
// ヘッダー完読後は、本文が要らない場合は接続ごと閉じる。
Response readResponse(WiFiClientSecure &client, uint32_t start, bool wantBody,
                      std::string *bodyOut) {
    Response response;
    uint32_t last = millis();
    std::string line;
    long contentLength = -1;
    bool chunked = false;
    bool headersDone = false;
    for (size_t count = 0; count < 8192 && !expired(millis(), start, last);) {
        int c = client.available() > 0 ? client.read() : -1;
        if (c < 0) {
            if (!client.connected()) break;
            delay(1);
            continue;
        }
        ++count;
        last = millis();
        if (c != '\n') {
            if (!c) return {};
            line += static_cast<char>(c);
            continue;
        }
        if (line.empty() || line.back() != '\r') return {};
        line.pop_back();
        if (!response.status) {
            if (line.size() < 12 || (line.compare(0, 9, "HTTP/1.1 ") != 0 &&
                                    line.compare(0, 9, "HTTP/1.0 ") != 0)
                || line.find_first_not_of("0123456789", 9) < 12
                || (line.size() > 12 && line[12] != ' ')) return {};
            response.status = atoi(line.substr(9, 3).c_str());
            if (response.status < 100) return {};
        } else if (line.empty()) {
            headersDone = true;
            break;
        } else if (strncasecmp(line.c_str(), "Date:", 5) == 0) {
            auto first = line.find_first_not_of(" \t", 5);
            if (first != std::string::npos) line.erase(line.find_last_not_of(" \t") + 1);
            response.dates.add(first == std::string::npos ? nullptr : line.c_str() + first,
                               BUILD_EPOCH_SECONDS);
        } else if (strncasecmp(line.c_str(), "Content-Length:", 15) == 0) {
            contentLength = atol(line.c_str() + 15);
        } else if (strncasecmp(line.c_str(), "Transfer-Encoding:", 18) == 0
                   && line.find("chunked") != std::string::npos) {
            chunked = true;
        }
        line.clear();
    }
    if (!headersDone) return {};
    if (!wantBody) return response;
    std::string raw;
    last = millis();
    while (!expired(millis(), start, last)) {
        if (contentLength >= 0 && static_cast<long>(raw.size()) >= contentLength) break;
        if (raw.size() > 4096) return {};
        if (client.available() <= 0) {
            if (!client.connected()) break;
            delay(1);
            continue;
        }
        const int c = client.read();
        if (c < 0) {
            if (!client.connected()) break;
            delay(1);
            continue;
        }
        if (!c) return {};
        raw += static_cast<char>(c);
        last = millis();
    }
    if (contentLength >= 0 && static_cast<long>(raw.size()) < contentLength) return {};
    if (chunked) {
        if (!dechunk(raw, *bodyOut)) return {};
    } else if (contentLength >= 0) {
        *bodyOut = raw.substr(0, static_cast<size_t>(contentLength));
    } else {
        *bodyOut = raw;
    }
    if (bodyOut->size() > 1024) return {};
    return response;
}

// body が空なら署名なし timeset（パスの向き先は呼び出し側が決める）。
// POST ごとに署名時刻と nonce を作り直す。wantBody のときは応答本文
// も受け取る。
Response exchange(const Config &config, const std::string &body, const std::string &path,
                  const char *resource, bool wantBody, std::string *bodyOut) {
    WiFiClientSecure client;
    const uint32_t start = millis();
    client.setCACert(config.server_ca_pem.c_str());
    client.setHandshakeTimeout(4);
    client.setTimeout(3);
    if (!client.connect(config.server_host.c_str(), config.server_port, 3000)) {
        Response failure;
        failure.connectFailed = true;
        return failure;
    }
    std::string request = body.empty() ? "GET " : "POST ";
    request += path;
    if (body.empty()) request += "?mode=timeset";
    request += " HTTP/1.1\r\nHost: ";
    request += config.server_host.c_str();
    if (config.server_port != 443) request += ":" + std::to_string(config.server_port);
    request += "\r\nConnection: close\r\n";
    if (!body.empty() && !addSignature(request, config, body, resource)) return {};
    request += "\r\n" + body;
    uint32_t last = millis();
    for (size_t pos = 0; pos < request.size();) {
        if (expired(millis(), start, last) || !client.connected()) return {};
        size_t n = client.write(reinterpret_cast<const uint8_t *>(request.data() + pos),
                                request.size() - pos);
        if (n > request.size() - pos) return {};
        if (!n) {
            delay(1);
            continue;
        }
        pos += n;
        last = millis();
    }
    return readResponse(client, start, wantBody, bodyOut);
}

Response requestHttp(const Config &config, const std::string &body) {
    return exchange(config, body, config.server_path.c_str(), "readings", false, nullptr);
}

const char *clockName(Clock clock) {
    switch (clock) {
    case Clock::Build: return "ビルド時刻";
    case Clock::Ntp: return "NTP仮時刻";
    default: return "現在時刻";
    }
}

bool timeset(const Config &config, bool allowFallback) {
    synced = false;
    timeval before = {};
    if (gettimeofday(&before, nullptr) != 0) return false;
    const uint32_t start = micros();
    const Clock tried = before.tv_sec < BUILD_EPOCH_SECONDS ? Clock::Build : pendingClock;
    pendingClock = Clock::Current;
    if (tried == Clock::Build && !setClock(BUILD_EPOCH_SECONDS)) {
        Serial.println("[時刻] ビルド時刻の設定に失敗しました");
        return false;
    }
    if (tried == Clock::Ntp && !provisionalClock(config)) {
        Serial.println("[時刻] NTP仮時刻の取得に失敗しました");
        return false;
    }

    const auto result = requestHttp(config, "");
    synced = result.status == 401 && result.applyDate();
    if (synced) {
        const int64_t jump = static_cast<int64_t>(time(nullptr)) - before.tv_sec;
        Serial.printf("[時刻] 同期しました 同期元=サーバー応答のDate（試行=%s） 変化=%+lld秒\n",
                      clockName(tried), static_cast<long long>(jump));
    } else {
        Serial.printf("[時刻] 同期に失敗しました 試行=%s 接続失敗=%s HTTP状態=%d\n",
                      clockName(tried), result.connectFailed ? "あり" : "なし",
                      result.status);
    }
    if (!synced && tried != Clock::Current && before.tv_sec >= BUILD_EPOCH_SECONDS) {
        // 障害中に仮時刻を残さない。繰り返しても秒未満を切り捨てない。
        const int64_t usec = before.tv_usec + (micros() - start);
        setClock(before.tv_sec + usec / 1000000, usec % 1000000);
    }
    if (allowFallback)
        pendingClock = time_sync::nextClock(tried, result.connectFailed, config.ntp_enabled);
    return synced;
}
}

bool probeReachable(const Config &config) {
    // timeset と同じ経路（TLS 接続＋要求の書き込み＋応答ヘッダー）で
    // 確認する。応答の成否は問わず、HTTP 状態が取れれば到達とみなす。
    const auto result = requestHttp(config, "");
    return !result.connectFailed && result.status != 0;
}

namespace {
// 測定1件を送る共通処理。restamp が真なら、時刻合わせの直後と 401 の
// 補正後に measuredAt を現在の時刻で作り直す（現在分の送信）。偽なら
// measuredAt は固定する（バッファ済みレコードの再送）。
SendOutcome post(const Config &config, const readings::Sample &sample,
                 int64_t &measuredAt, bool restamp) {
    if (!synced && !timeset(config, true)) return SendOutcome::Failed;
    if (restamp) measuredAt = time(nullptr);
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto body = sample.json(measuredAt);
        const auto result = requestHttp(config, body);
        if (failures.needsSync(result.connectFailed)) synced = false;
        const time_t beforeApply = time(nullptr);
        bool applied = result.applyDate();
        if (applied) {
            synced = true;
            const int64_t jump = static_cast<int64_t>(time(nullptr)) - beforeApply;
            if (jump >= 2 || jump <= -2)
                Serial.printf("[時刻] サーバー応答のDateで補正しました 変化=%+lld秒\n",
                              static_cast<long long>(jump));
        }
        using time_sync::RetryDecision;
        switch (time_sync::decideRetry(result.status, attempt, applied)) {
        case RetryDecision::NoRetry:
            if (result.status == 200) return SendOutcome::Sent;
            if (result.status == 400 || result.status == 409) return SendOutcome::Rejected;
            return SendOutcome::Failed;
        case RetryDecision::StopAndUnsync:
            synced = false;
            return SendOutcome::Failed;
        case RetryDecision::RetryAfterTimeset:
            if (!timeset(config, false)) return SendOutcome::Failed;
            if (restamp) measuredAt = time(nullptr);
            break;
        case RetryDecision::RetryAfterDate:
            if (restamp) measuredAt = time(nullptr);
            break;
        }
    }
    return SendOutcome::Failed;
}
} // namespace

SendOutcome sendCurrent(const Config &config, const readings::Sample &sample,
                        int64_t &measuredAtOut) {
    measuredAtOut = time(nullptr);
    return post(config, sample, measuredAtOut, true);
}

SendOutcome sendRecord(const Config &config, const readings::Sample &sample,
                       int64_t measuredAt) {
    return post(config, sample, measuredAt, false);
}

namespace {
// 本文固定の署名つき POST（起動イベント・ベースライン用）。測定の
// post() と同じ時刻合わせと 401 の補正規則で送る。本文は作り直さ
// ない。responseBody があれば応答本文も受け取る。
SendOutcome postFixed(const Config &config, const std::string &path, const char *resource,
                      const std::string &body, std::string *responseBody) {
    if (!synced && !timeset(config, true)) return SendOutcome::Failed;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto result = exchange(config, body, path, resource,
                                     responseBody != nullptr, responseBody);
        if (failures.needsSync(result.connectFailed)) synced = false;
        const time_t beforeApply = time(nullptr);
        const bool applied = result.applyDate();
        if (applied) {
            synced = true;
            const int64_t jump = static_cast<int64_t>(time(nullptr)) - beforeApply;
            if (jump >= 2 || jump <= -2)
                Serial.printf("[時刻] サーバー応答のDateで補正しました 変化=%+lld秒\n",
                              static_cast<long long>(jump));
        }
        using time_sync::RetryDecision;
        switch (time_sync::decideRetry(result.status, attempt, applied)) {
        case RetryDecision::NoRetry:
            if (result.status == 200) return SendOutcome::Sent;
            if (result.status == 400 || result.status == 409) return SendOutcome::Rejected;
            return SendOutcome::Failed;
        case RetryDecision::StopAndUnsync:
            synced = false;
            return SendOutcome::Failed;
        case RetryDecision::RetryAfterTimeset:
            if (!timeset(config, false)) return SendOutcome::Failed;
            break;
        case RetryDecision::RetryAfterDate:
            break;
        }
    }
    return SendOutcome::Failed;
}
} // namespace

SendOutcome sendBootEvent(const Config &config, int resetReason,
                          const char *resetReasonText, const char *firmwareVersion) {
    if (!synced && !timeset(config, true)) return SendOutcome::Failed;
    // 起動時刻は、同期済みの現在時刻から稼働時間を引いて求める。
    const int64_t occurredAt = static_cast<int64_t>(time(nullptr))
        - static_cast<int64_t>(esp_timer_get_time() / 1000000);
    const auto body = bootEventJson(occurredAt, resetReason, resetReasonText, firmwareVersion);
    return postFixed(config, upload_auth::eventsPath(config.server_path.c_str()),
                     "events", body, nullptr);
}

BaselineFetch fetchBaseline(const Config &config, uint16_t &eco2Code, uint16_t &tvocCode,
                            int64_t &savedAt) {
    std::string responseBody;
    const auto outcome = postFixed(config,
                                   upload_auth::baselinePath(config.server_path.c_str()),
                                   "baseline", baselineFetchJson(), &responseBody);
    if (outcome != SendOutcome::Sent) return BaselineFetch::Failed;
    uint16_t eco2 = 0, tvoc = 0;
    int64_t saved = 0;
    switch (parseBaselineResponse(responseBody, eco2, tvoc, saved)) {
    case BaselineParse::Got:
        eco2Code = eco2;
        tvocCode = tvoc;
        savedAt = saved;
        return BaselineFetch::Got;
    case BaselineParse::None:
        return BaselineFetch::None;
    default:
        return BaselineFetch::Failed;
    }
}

SendOutcome sendBaseline(const Config &config, uint16_t eco2Code, uint16_t tvocCode,
                         bool &storedOut) {
    storedOut = false;
    std::string responseBody;
    const auto outcome = postFixed(config,
                                   upload_auth::baselinePath(config.server_path.c_str()),
                                   "baseline", baselineSaveJson(eco2Code, tvocCode),
                                   &responseBody);
    if (outcome == SendOutcome::Sent) {
        bool stored = false;
        if (parseStoredResponse(responseBody, stored)) storedOut = stored;
    }
    return outcome;
}
}
