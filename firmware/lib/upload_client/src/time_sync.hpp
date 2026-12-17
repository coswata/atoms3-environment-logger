#pragma once

// 時刻同期の判定部分（docs/api.md）。Arduino に依存しないためホストで
// 実挙動テストできる。同期の根拠は TLS 検証済み応答の Date だけであり、
// NTP は仮時刻にしか使わない。その配線は upload_client.cpp にある。

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace time_sync
{
    inline bool isLeap(int year)
    {
        return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    }

    // 1970-01-01 からの日数（proleptic Gregorian、TZ 非依存）。
    inline int64_t daysFromCivil(int year, int month, int day)
    {
        year -= month <= 2 ? 1 : 0;
        const int64_t era = (year >= 0 ? year : year - 399) / 400;
        const int yoe = (int)(year - era * 400);
        const int mp = month > 2 ? month - 3 : month + 9;
        const int doy = (153 * mp + 2) / 5 + day - 1;
        const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    // IMF-fixdate の厳密解析。例: "Sun, 06 Nov 1994 08:49:37 GMT"
    // 曜日名と実際の曜日、月名、暦の妥当性、GMT まで確認し、Unix 秒を返す。
    inline bool parseImfFixdate(const char *text, int64_t &epoch_out)
    {
        if (text == nullptr || std::strlen(text) != 29)
        {
            return false;
        }
        static const char *weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        int weekday = -1;
        int month = -1;
        for (int i = 0; i < 7; i++)
        {
            if (std::strncmp(text, weekdays[i], 3) == 0) weekday = i;
        }
        for (int i = 0; i < 12; i++)
        {
            if (std::strncmp(text + 8, months[i], 3) == 0) month = i + 1;
        }
        if (weekday < 0 || month < 0 || std::strncmp(text + 3, ", ", 2) != 0 ||
            text[7] != ' ' || text[11] != ' ' || text[16] != ' ' ||
            text[19] != ':' || text[22] != ':' || std::strcmp(text + 25, " GMT") != 0)
        {
            return false;
        }
        const auto digits = [&](int pos, int count, int &out) {
            out = 0;
            for (int i = 0; i < count; i++)
            {
                const char c = text[pos + i];
                if (c < '0' || c > '9') return false;
                out = out * 10 + (c - '0');
            }
            return true;
        };
        int day = 0, year = 0, hour = 0, minute = 0, second = 0;
        if (!digits(5, 2, day) || !digits(12, 4, year) || !digits(17, 2, hour) ||
            !digits(20, 2, minute) || !digits(23, 2, second))
        {
            return false;
        }
        static const int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int max_day = days_in_month[month - 1] + (month == 2 && isLeap(year) ? 1 : 0);
        if (year < 1970 || year > 9999 || day < 1 || day > max_day ||
            hour > 23 || minute > 59 || second > 60)
        {
            return false;
        }
        // うるう秒（60）は 59 として扱う。
        if (second == 60) second = 59;
        const int64_t days = daysFromCivil(year, month, day);
        // 1970-01-01 は木曜（4）。
        const int actual_weekday = (int)(((days % 7) + 7 + 4) % 7);
        if (actual_weekday != weekday)
        {
            return false;
        }
        epoch_out = days * 86400 + hour * 3600 + minute * 60 + second;
        return true;
    }

    // Date の受理条件のうち時刻の分（TLS 検証済みであることは呼び出し側）。
    // サーバー時計が大きく狂った未来時刻は端末単独では区別できないため、
    // TLS 接続先を時刻源として信じる（docs/api.md）。
    inline bool dateAcceptable(int64_t epoch, int64_t build_epoch)
    {
        return epoch >= build_epoch;
    }

    enum class RetryDecision
    {
        NoRetry,          // 非 401、または通信失敗
        RetryAfterDate,   // 401 応答の Date で再同期済み。1回だけ再送
        RetryAfterTimeset,// 401 で Date 無効。timeset で再同期できたら1回だけ再送
        StopAndUnsync,    // 2回目の 401。周期を止め、次周期は timeset から
    };

    // attempt は 0（初回）/ 1（再送）。
    inline RetryDecision decideRetry(int status, int attempt, bool date_applied)
    {
        if (status != 401)
        {
            return RetryDecision::NoRetry;
        }
        if (attempt >= 1)
        {
            return RetryDecision::StopAndUnsync;
        }
        return date_applied ? RetryDecision::RetryAfterDate
                            : RetryDecision::RetryAfterTimeset;
    }

    // NTP 応答（48バイト）の検証と送信時刻の取り出し。仮時刻専用。
    // mode=4（server）、stratum 1..15、送信時刻が非ゼロであることを見る。
    inline bool parseNtpResponse(const uint8_t *packet, size_t length, int64_t &epoch_out)
    {
        if (packet == nullptr || length < 48)
        {
            return false;
        }
        const int mode = packet[0] & 0x07;
        const int stratum = packet[1];
        if (mode != 4 || stratum < 1 || stratum > 15)
        {
            return false;
        }
        const uint32_t seconds = ((uint32_t)packet[40] << 24) | ((uint32_t)packet[41] << 16) |
                                 ((uint32_t)packet[42] << 8) | (uint32_t)packet[43];
        if (seconds == 0)
        {
            return false;
        }
        // NTP 紀元（1900）から Unix 紀元（1970）へ。2036 年の巻き戻り後は
        // 小さい値になるため、1周分を足して解釈する。
        int64_t ntp = seconds;
        if (seconds < 2208988800u)
        {
            ntp += 4294967296LL;
        }
        epoch_out = ntp - 2208988800LL;
        return true;
    }
}
