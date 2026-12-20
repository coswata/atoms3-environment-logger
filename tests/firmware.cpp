#include <cassert>
#include <cstring>
#include <iostream>
#include "baseline.hpp"
#include "boot_event.hpp"
#include "display_color.hpp"
#include "failure_log.hpp"
#include "i2c_recovery.hpp"
#include "readings.hpp"
#include "reboot_guard.hpp"
#include "response_deadline.hpp"
#include "send_buffer.hpp"
#include "time_sync.hpp"
#include "upload_auth.hpp"
#include "wifi_escape.hpp"
#include "wifi_policy.hpp"

int main() {
    using namespace readings;
    assert(rounded(-1.125, 100, -4000, 8500) == -113);
    assert(rounded(1.125, 100, -4000, 8500) == 113);
    assert(rounded(NAN, 100, 0, 10000) == missing);
    assert(rounded(8501, 1, -4000, 8500) == missing);
    assert(rounded(30000, 1, 30000, 110000) == 30000);
    assert(rounded(110001, 1, 30000, 110000) == missing);
    Sample s;
    assert(s.flags() == 31);
    s.sht.set(0, 2160, 4820);
    s.qmp.set(0, 2200, 101325);
    s.scd.set(0, 2230, 4750, 610);
    s.iaq.set(0, 25, 460);
    s.raw.second = 12000;
    assert(s.flags() == 16);
    const auto body = s.json(1800000000);
    std::cout << body << '\n';
    std::string hash;
    std::cin >> hash;
    uint8_t nonce[16] = {};
    std::cout << upload_auth::canonical("example-device", "1800000001",
        upload_auth::hexLower(nonce, sizeof(nonce)), body.size(), hash);
    s.raw.set(0, 0, 65535);
    const auto complete = s;
    s.sht.clear();
    assert(s.flags() == 1);
    s = complete;
    s.qmp.clear();
    assert(s.flags() == 2);
    s = complete;
    s.scd.clear();
    assert(s.flags() == 4);
    s = complete;
    s.iaq.clear();
    assert(s.flags() == 8);
    s = complete;
    s.expire(sgpAge);
    assert(s.flags() == 0);
    s.expire(sgpAge + 1);
    assert(s.flags() == 24);
    // 401 後に時計を補正し、再送までに期限切れになった値は送らない。
    const auto retryBody = s.json(1800003600);
    assert(retryBody.find("\"measured_at\":1800003600,") != std::string::npos);
    assert(retryBody.find("\"sgp30_tvoc_ppb\":null,") != std::string::npos);
    assert(retryBody.find("\"error_flags\":24}") != std::string::npos);
    s.expire(envAge + 1);
    assert(s.flags() == 27);
    s.expire(scdAge + 1);
    assert(s.flags() == 31);
    assert(!s.sht.set(1, 2160, missing) && s.sht.first == missing);
    s.scd.set(UINT32_MAX - 100, 0, 0, 0);
    s.expire(20);
    assert(s.scd.valid());
    using namespace time_sync;
    int64_t epoch;
    assert(parseImfFixdate("Sun, 06 Nov 1994 08:49:37 GMT", epoch) && epoch == 784111777);
    assert(!dateAcceptable(epoch, epoch + 1));
    assert(dateAcceptable(epoch, epoch));
    assert(dateAcceptable(epoch + 7305LL * 86400, epoch));
    assert(!dateAcceptable(epoch + 7305LL * 86400 + 1, epoch));
    uint8_t ntp[48] = {4, 1};
    ntp[43] = 1; // 2036年の折り返し直後
    int64_t provisional;
    assert(parseNtpResponse(ntp, sizeof(ntp), provisional));
    assert(!dateAcceptable(provisional, epoch));

    Dates dates;
    assert(!dates.valid());
    dates.add("Sun, 06 Nov 1994 08:49:37 GMT", epoch);
    dates.add("Sun, 06 Nov 1994 08:49:37 GMT", epoch);
    assert(dates.valid() && dates.latest == epoch);
    dates.add("Sun, 06 Nov 1994 08:49:47 GMT", epoch);
    dates.add("Sun, 06 Nov 1994 08:49:46 GMT", epoch);
    assert(dates.valid() && dates.latest == epoch + 10);
    dates.add("Sun, 06 Nov 1994 08:49:48 GMT", epoch);
    assert(!dates.valid());
    for (const char *bad : {"", "invalid", "Sun, 06 Nov 1994 08:49:36 GMT"}) {
        Dates mixed;
        mixed.add(bad, epoch);
        mixed.add("Sun, 06 Nov 1994 08:49:37 GMT", epoch);
        assert(!mixed.valid());
    }

    ConnectFailures failures;
    assert(!failures.needsSync(true) && !failures.needsSync(true));
    assert(!failures.needsSync(false));
    assert(!failures.needsSync(true) && !failures.needsSync(true));
    assert(failures.needsSync(true) && !failures.needsSync(true));
    assert(nextClock(Clock::Current, true, true) == Clock::Ntp);
    assert(nextClock(Clock::Build, true, true) == Clock::Ntp);
    assert(nextClock(Clock::Ntp, true, true) == Clock::Current);
    for (Clock tried : {Clock::Current, Clock::Build, Clock::Ntp}) {
        assert(nextClock(tried, true, false) == Clock::Current);
        assert(nextClock(tried, false, true) == Clock::Current);
        assert(nextClock(tried, false, false) == Clock::Current);
    }
    // Wi-Fi: 切断が猶予時間を超えて続いたときだけ再接続を許す。
    using namespace wifi_manager;
    DisconnectTracker disc;
    assert(!disc.tripped(false, 1000));
    assert(!disc.tripped(false, 1000 + kDisconnectGraceMs - 1));
    assert(disc.tripped(false, 1000 + kDisconnectGraceMs));
    assert(!disc.tripped(true, 5000));           // 戻れば数え直す
    assert(!disc.tripped(false, 6000));
    assert(disc.tripped(false, 6000 + kDisconnectGraceMs));
    DisconnectTracker wrap;
    assert(!wrap.tripped(false, UINT32_MAX - 1000));
    assert(wrap.tripped(false, kDisconnectGraceMs - 1001));  // 桁あふれをまたいでも判定する
    assert(retryWaitMs(1) == 30000);
    assert(retryWaitMs(2) == 60000);
    assert(retryWaitMs(3) == 120000);
    assert(retryWaitMs(9) == 120000);
    // 切断理由コードの説明: 主要なコードは専用の文言、未知は「不明」。
    assert(std::strcmp(disconnectReasonText(201), "APが見つからない") == 0);
    assert(std::strcmp(disconnectReasonText(202), "認証失敗") == 0);
    assert(std::strcmp(disconnectReasonText(15), "4ウェイハンドシェイク時間切れ") == 0);
    assert(std::strcmp(disconnectReasonText(16), "グループ鍵更新の時間切れ") == 0);
    assert(std::strcmp(disconnectReasonText(8), "関連付けを解いて離脱") == 0);
    assert(std::strcmp(disconnectReasonText(999), "不明") == 0);
    assert(std::strcmp(disconnectReasonText(-1), "不明") == 0);

    // 送信失敗の記録: 最初の失敗と60秒ごとのダンプ、成功での復帰回数。
    using namespace upload_client;
    FailureLog failureLog;
    assert(failureLog.noteFailure(1000));        // 最初の失敗は必ず出す
    assert(!failureLog.noteFailure(11000));
    assert(!failureLog.noteFailure(60999));
    assert(failureLog.noteFailure(61000));       // 60秒空けば出す
    assert(failureLog.consecutive == 4);
    assert(failureLog.noteSuccess() == 4);
    assert(failureLog.consecutive == 0);
    assert(failureLog.noteSuccess() == 0);       // 失敗が無ければ復帰扱いにしない
    assert(failureLog.noteFailure(200000));      // 復帰後の最初の失敗は出す
    FailureLog wrapLog;
    assert(wrapLog.noteFailure(UINT32_MAX - 1000));
    assert(!wrapLog.noteFailure(1000));          // 桁あふれをまたいでも間隔を守る
    assert(wrapLog.noteFailure(60000 - 1001));

    // I2C: 全グループ失敗が続いたときだけ、間隔を空けて復帰を試す。
    i2c_recovery::Tracker recovery;
    assert(!recovery.note(true, 0));
    assert(!recovery.note(true, 1000));
    assert(!recovery.note(false, 2000));         // 1つでも成功すれば数え直す
    assert(!recovery.note(true, 3000));
    assert(!recovery.note(true, 4000));
    assert(recovery.note(true, 5000));
    assert(!recovery.note(true, 6000));
    assert(!recovery.note(true, 7000));
    assert(!recovery.note(true, 8000));          // 最小間隔の内側では繰り返さない
    assert(!recovery.note(true, 34999));
    assert(recovery.note(true, 35000));

    // 画面の背景色: 現行スケッチと同じグラデーションと境界。
    using namespace display_color;
    assert(co2Color565(0) == 0x07e0);            // 緑
    assert(co2Color565(400) == 0x07e0);
    assert(co2Color565(1000) == 0xffe0);         // 黄
    assert(co2Color565(2000) == 0xf800);         // 赤
    assert(co2Color565(40000) == 0xf800);
    const auto mid1 = co2Color(700);             // 緑と黄の中間
    assert(mid1.r == 127 && mid1.g == 255 && mid1.b == 0);
    const auto mid2 = co2Color(1500);            // 黄と赤の中間
    assert(mid2.r == 255 && mid2.g == 127 && mid2.b == 0);
    assert(quantize(705) == 700 && quantize(709) == 700 && quantize(710) == 710);
    assert(co2Color565(705) == co2Color565(700));  // 背景だけ刻みで丸める

    assert(!parseImfFixdate("Mon, 06 Nov 1994 08:49:37 GMT", epoch));
    assert(decideRetry(401, 0, true) == RetryDecision::RetryAfterDate);
    assert(decideRetry(401, 0, false) == RetryDecision::RetryAfterTimeset);
    assert(decideRetry(401, 1, true) == RetryDecision::StopAndUnsync);
    assert(decideRetry(500, 0, false) == RetryDecision::NoRetry);
    assert(upload_client::expired(9000, 0, 8999));
    assert(upload_client::expired(3000, 0, 0));
    assert(!upload_client::expired(50, UINT32_MAX - 200, 0));

    // Wi-Fi 脱出: 連続6回の送信失敗で見直しが発動し、成功で数え直す。
    {
        using namespace wifi_manager;
        SendFailureTracker tracker;
        for (int i = 0; i < 5; ++i) assert(!tracker.noteFailure());
        assert(tracker.noteFailure());           // 6回目で発動
        assert(!tracker.noteFailure());          // 発動後は数え直し
        tracker.noteReviewFailed();
        tracker.noteReviewFailed();
        assert(!tracker.rebootDue());
        tracker.noteReviewFailed();
        assert(tracker.rebootDue());             // 見直しの失敗3回で格上げ
        tracker.noteSuccess();
        assert(!tracker.rebootDue());
        for (int i = 0; i < 5; ++i) assert(!tracker.noteFailure());
        assert(tracker.noteFailure());
        tracker.noteReviewFailed();
        tracker.noteReviewAdopted();             // 採用できれば失敗は数え直す
        assert(!tracker.rebootDue());
    }
    // 回避: 時計が合っている間だけ記録し、期間が過ぎれば解ける。
    {
        using namespace wifi_manager;
        Avoidance avoidance;
        avoidance.ensureInit();
        const int64_t t0 = 1800000000;
        assert(!avoidance.avoided(0, t0, true));
        avoidance.noteFailure(0, t0, false);     // 時計が合わなければ記録しない
        assert(!avoidance.avoided(0, t0, true));
        avoidance.noteFailure(0, t0, true);
        assert(avoidance.avoided(0, t0, true));
        assert(avoidance.avoided(0, t0 + kAvoidWindowSec - 1, true));
        assert(!avoidance.avoided(0, t0 + kAvoidWindowSec, true));
        assert(!avoidance.avoided(0, t0, false)); // 判定も時計が要る
        assert(!avoidance.avoided(1, t0, true));  // 他の回線には影響しない
        avoidance.noteFailure(0, t0, true);
        avoidance.noteSuccess(0);                 // 成功したら解除
        assert(!avoidance.avoided(0, t0, true));
        avoidance.noteFailure(3, t0, true);       // 範囲外は無視
        avoidance.noteFailure(-1, t0, true);
    }
    // 見直しの順序: 現在以外を優先順（回避中は後回し）、現在は最後。
    {
        using namespace wifi_manager;
        int order[kMaxAvoidNetworks];
        const bool none[3] = {false, false, false};
        assert(reviewOrder(2, none, 3, order) == 3);
        assert(order[0] == 0 && order[1] == 1 && order[2] == 2);
        const bool avoid0[3] = {true, false, false};
        assert(reviewOrder(2, avoid0, 3, order) == 3);
        assert(order[0] == 1 && order[1] == 0 && order[2] == 2);
        assert(reviewOrder(0, none, 3, order) == 3);
        assert(order[0] == 1 && order[1] == 2 && order[2] == 0);
        assert(reviewOrder(-1, none, 3, order) == 3);
        assert(order[0] == 0 && order[1] == 1 && order[2] == 2);
        assert(reviewOrder(1, none, 2, order) == 2);
        assert(order[0] == 0 && order[1] == 1);
    }
    // 再起動の上限: 1時間に3回まで。窓が過ぎれば数え直す。
    {
        reboot_guard::RebootGuard guard;
        const int64_t t0 = 1800000000;
        assert(guard.allow(t0));
        assert(guard.allow(t0 + 60));
        assert(guard.allow(t0 + 120));
        assert(!guard.allow(t0 + 180));
        assert(guard.allow(t0 + reboot_guard::kWindowSec));
        assert(guard.allow(t0 + reboot_guard::kWindowSec + 10));
        reboot_guard::RebootGuard rewound;
        assert(rewound.allow(t0 + 1000));
        assert(rewound.allow(t0));               // 巻き戻りでは固まらない
    }
    // I2C 格上げ: 復帰の試行3回で発動し、成功周期で数え直す。
    {
        i2c_recovery::Escalation escalation;
        assert(!escalation.noteAttempt());
        assert(!escalation.noteAttempt());
        escalation.noteSuccess();
        assert(!escalation.noteAttempt());
        assert(!escalation.noteAttempt());
        assert(escalation.noteAttempt());
    }
    // 送信バッファ: 詰めて戻すと本文が一致し、古い順に保持する。
    {
        using namespace upload_client;
        const auto packed = packRecord(complete, 1800000000);
        assert(packed.measuredAt == 1800000000u);
        assert(unpackSample(packed).json(1800000000) == complete.json(1800000000));
        assert(unpackSample(packed).flags() == complete.flags());
        // 全欠測でも往復する。
        const Sample emptySample;
        assert(unpackSample(packRecord(emptySample, 1800000000)).json(1800000000)
               == emptySample.json(1800000000));
        // raw の片側欠測と、欠測と紛らわしい範囲端の値（65535）を保持する。
        Sample edge = complete;
        edge.raw.first = 65535;
        edge.raw.second = missing;
        const auto edgePacked = packRecord(edge, 1800000100);
        assert(unpackSample(edgePacked).json(1800000100) == edge.json(1800000100));
        Sample edge2 = complete;
        edge2.sht.set(0, -4000, 10000);
        edge2.qmp.set(0, 8500, 110000);
        edge2.scd.set(0, -4000, 0, 40000);
        edge2.iaq.set(0, 60000, 60000);
        assert(unpackSample(packRecord(edge2, 1800000200)).json(1800000200)
               == edge2.json(1800000200));
        // グループ単位の欠測は他のグループへ漏れない。
        Sample partial = complete;
        partial.qmp.clear();
        const auto partialPacked = packRecord(partial, 1800000300);
        assert(unpackSample(partialPacked).json(1800000300) == partial.json(1800000300));
        assert(unpackSample(partialPacked).flags() == 2);

        // リング: 順序、巻き戻し、満杯時は最古を捨てて数える。
        BufferedRecord items[3];
        SendBuffer buffer(items, 3);
        assert(buffer.empty() && buffer.peek() == nullptr);
        buffer.push(packRecord(complete, 1000));
        buffer.push(packRecord(complete, 1010));
        buffer.push(packRecord(complete, 1020));
        assert(buffer.size() == 3 && buffer.peek()->measuredAt == 1000u);
        buffer.push(packRecord(complete, 1030));
        assert(buffer.size() == 3 && buffer.peek()->measuredAt == 1010u);
        assert(buffer.takeDropped() == 1 && buffer.takeDropped() == 0);
        assert(buffer.droppedTotal() == 1);
        buffer.pop();
        assert(buffer.peek()->measuredAt == 1020u);
        buffer.push(packRecord(complete, 1040));
        assert(buffer.size() == 3 && buffer.peek()->measuredAt == 1020u);
        buffer.pop();
        buffer.pop();
        assert(buffer.peek()->measuredAt == 1040u);
        buffer.pop();
        assert(buffer.empty());
        buffer.pop(); // 空でも安全
        buffer.noteDiscarded();
        assert(buffer.takeDropped() == 1 && buffer.droppedTotal() == 2);
        // 容量 0 では保持せず、追加分も捨て件数に入る。
        SendBuffer none(nullptr, 0);
        none.push(packRecord(complete, 2000));
        assert(none.empty() && none.peek() == nullptr);
        assert(none.takeDropped() == 1);

        // 再送の期限: ±21000秒以内だけ送る（サーバー範囲 ±21600秒の内側）。
        assert(kMaxResendAgeSec == 21000);
        const auto rec = packRecord(complete, 1800000000);
        assert(!resendExpired(rec, 1800000000));
        assert(!resendExpired(rec, 1800000000 + kMaxResendAgeSec));
        assert(resendExpired(rec, 1800000000 + kMaxResendAgeSec + 1));
        assert(!resendExpired(rec, 1800000000 - kMaxResendAgeSec));
        assert(resendExpired(rec, 1800000000 - kMaxResendAgeSec - 1));
    }

    // 起動イベント: リソース別の正規化文字列、送信先パス、本文。
    const std::string eventCanonical = upload_auth::canonicalFor(
        "events", "example-device", "1800000001",
        upload_auth::hexLower(nonce, sizeof(nonce)), body.size(), hash);
    assert(eventCanonical == "environment-events-v1\nPOST\nevents\nexample-device\n"
        "1800000001\n" + upload_auth::hexLower(nonce, sizeof(nonce)) + "\n"
        + std::to_string(body.size()) + "\n" + hash + "\n");
    assert(upload_auth::eventsPath("/env/readings.php") == "/env/events.php");
    assert(upload_auth::eventsPath("/readings.php") == "/events.php");
    assert(upload_auth::baselinePath("/env/readings.php") == "/env/baseline.php");
    assert(upload_client::bootEventJson(1800000000, 1, "電源投入", "1.4.0")
           == "{\"occurred_at\":1800000000,\"event_type\":\"boot\",\"detail\":"
              "{\"reset_reason\":1,\"reset_reason_text\":\"電源投入\","
              "\"firmware_version\":\"1.4.0\"}}");
    // ベースライン: 保存本文と、取得・保存の応答解釈。
    assert(upload_client::baselineSaveJson(35000, 34000)
           == "{\"eco2_code\":35000,\"tvoc_code\":34000}");
    assert(upload_client::baselineFetchJson() == "{}");
    uint16_t baseEco2 = 0, baseTvoc = 0;
    int64_t baseSaved = 0;
    assert(upload_client::parseBaselineResponse(
               "{\"ok\":true,\"baseline\":{\"eco2_code\":35000,\"tvoc_code\":34000,"
               "\"saved_at\":1800000000}}", baseEco2, baseTvoc, baseSaved)
           == upload_client::BaselineParse::Got);
    assert(baseEco2 == 35000 && baseTvoc == 34000 && baseSaved == 1800000000);
    assert(upload_client::parseBaselineResponse("{\"ok\":true,\"baseline\":null}",
               baseEco2, baseTvoc, baseSaved) == upload_client::BaselineParse::None);
    assert(upload_client::parseBaselineResponse("{\"ok\":true}",
               baseEco2, baseTvoc, baseSaved) == upload_client::BaselineParse::Invalid);
    assert(upload_client::parseBaselineResponse(
               "{\"ok\":true,\"baseline\":{\"eco2_code\":65536,\"tvoc_code\":1,"
               "\"saved_at\":1}}", baseEco2, baseTvoc, baseSaved)
           == upload_client::BaselineParse::Invalid);
    bool storedFlag = false;
    assert(upload_client::parseStoredResponse("{\"ok\":true,\"stored\":true}", storedFlag)
           && storedFlag);
    assert(upload_client::parseStoredResponse("{\"ok\":true,\"stored\":false}", storedFlag)
           && !storedFlag);
    assert(!upload_client::parseStoredResponse("{\"ok\":true}", storedFlag));
}
