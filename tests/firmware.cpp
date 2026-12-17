#include <cassert>
#include <iostream>
#include "readings.hpp"
#include "response_deadline.hpp"
#include "time_sync.hpp"
#include "upload_auth.hpp"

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
    assert(!parseImfFixdate("Mon, 06 Nov 1994 08:49:37 GMT", epoch));
    assert(decideRetry(401, 0, true) == RetryDecision::RetryAfterDate);
    assert(decideRetry(401, 0, false) == RetryDecision::RetryAfterTimeset);
    assert(decideRetry(401, 1, true) == RetryDecision::StopAndUnsync);
    assert(decideRetry(500, 0, false) == RetryDecision::NoRetry);
    assert(upload_client::expired(9000, 0, 8999));
    assert(upload_client::expired(3000, 0, 0));
    assert(!upload_client::expired(50, UINT32_MAX - 200, 0));
}
