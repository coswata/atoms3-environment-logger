#pragma once

// 送信に失敗した測定を SRAM 上のリングバッファに保持し、復帰後に
// 古い順へ再送するための純粋な変換・判定部分。Arduino に依存しない
// ためホストで実挙動テストできる。実メモリの確保と再送の実行は
// main.cpp / upload_client.cpp にある。再起動・電源断で保持内容は
// 失われる（仕様として受け入れる）。

#include <cstddef>
#include <cstdint>
#include "readings.hpp"

namespace upload_client
{
    // 1件の固定長レコード（32バイト）。欠測の有無は errorFlags
    // （グループ単位）と rawMissingMask（raw の片側欠測）から復元する
    // ため、値そのものは範囲いっぱいの値（raw の 65535 等）もそのまま
    // 保持できる。欠測の位置には 0 を入れ、復元時に使わない。
    struct BufferedRecord
    {
        uint32_t measuredAt = 0; // Unix 秒
        uint32_t pressurePa = 0; // qmp6988_pressure_pa
        int16_t shtTempC100 = 0;
        int16_t qmpTempC100 = 0;
        int16_t scdTempC100 = 0;
        uint16_t shtHumidityRh100 = 0;
        uint16_t scdHumidityRh100 = 0;
        uint16_t scdCo2Ppm = 0;
        uint16_t sgpTvocPpb = 0;
        uint16_t sgpEco2Ppm = 0;
        uint16_t sgpRawH2 = 0;
        uint16_t sgpRawEthanol = 0;
        uint8_t errorFlags = 0;
        uint8_t rawMissingMask = 0; // bit0: raw H2 が欠測、bit1: raw ethanol が欠測
    };
    static_assert(sizeof(BufferedRecord) == 32, "レコードは32バイト固定");

    // 測定をレコードへ詰める。
    inline BufferedRecord packRecord(const readings::Sample &sample, int64_t measuredAt)
    {
        const auto keep = [](int value) {
            return value == readings::missing ? 0 : value;
        };
        BufferedRecord record;
        record.measuredAt = static_cast<uint32_t>(measuredAt);
        record.pressurePa = static_cast<uint32_t>(keep(sample.qmp.second));
        record.shtTempC100 = static_cast<int16_t>(keep(sample.sht.first));
        record.qmpTempC100 = static_cast<int16_t>(keep(sample.qmp.first));
        record.scdTempC100 = static_cast<int16_t>(keep(sample.scd.first));
        record.shtHumidityRh100 = static_cast<uint16_t>(keep(sample.sht.second));
        record.scdHumidityRh100 = static_cast<uint16_t>(keep(sample.scd.second));
        record.scdCo2Ppm = static_cast<uint16_t>(keep(sample.scd.third));
        record.sgpTvocPpb = static_cast<uint16_t>(keep(sample.iaq.first));
        record.sgpEco2Ppm = static_cast<uint16_t>(keep(sample.iaq.second));
        record.sgpRawH2 = static_cast<uint16_t>(keep(sample.raw.first));
        record.sgpRawEthanol = static_cast<uint16_t>(keep(sample.raw.second));
        record.errorFlags = static_cast<uint8_t>(sample.flags());
        record.rawMissingMask = static_cast<uint8_t>(
            (sample.raw.first == readings::missing ? 1 : 0) |
            (sample.raw.second == readings::missing ? 2 : 0));
        return record;
    }

    // レコードから測定を復元する。json(measuredAt) の本文は元の測定と
    // 一致する（flags() の再計算結果も元の errorFlags と一致する）。
    inline readings::Sample unpackSample(const BufferedRecord &record)
    {
        const auto value = [](int stored, bool missing) {
            return missing ? readings::missing : stored;
        };
        const int flags = record.errorFlags;
        readings::Sample sample;
        sample.sht.first = value(record.shtTempC100, flags & (1 << 0));
        sample.sht.second = value(record.shtHumidityRh100, flags & (1 << 0));
        sample.qmp.first = value(record.qmpTempC100, flags & (1 << 1));
        sample.qmp.second = value(static_cast<int>(record.pressurePa), flags & (1 << 1));
        sample.scd.first = value(record.scdTempC100, flags & (1 << 2));
        sample.scd.second = value(record.scdHumidityRh100, flags & (1 << 2));
        sample.scd.third = value(record.scdCo2Ppm, flags & (1 << 2));
        sample.iaq.first = value(record.sgpTvocPpb, flags & (1 << 3));
        sample.iaq.second = value(record.sgpEco2Ppm, flags & (1 << 3));
        sample.raw.first = value(record.sgpRawH2, record.rawMissingMask & 1);
        sample.raw.second = value(record.sgpRawEthanol, record.rawMissingMask & 2);
        return sample;
    }

    // サーバーが受け付ける measured_at の範囲（docs/api.md: サーバー
    // 時刻との差が ±21600秒＝6時間）に余裕を持たせた再送の上限。
    // これより古い（または未来の）レコードは送っても 400 で拒否
    // されるため、再送せずに破棄して滞留を解消する。
    constexpr int64_t kMaxResendAgeSec = 21000;
    inline bool resendExpired(const BufferedRecord &record, int64_t now)
    {
        const int64_t at = record.measuredAt;
        return now - at > kMaxResendAgeSec || at - now > kMaxResendAgeSec;
    }

    // 呼び出し側が確保した固定配列を使うリングバッファ。満杯時は
    // 最古を捨てて新しいものを入れ、捨てた件数を数える。
    class SendBuffer
    {
    public:
        SendBuffer(BufferedRecord *storage, std::size_t capacity)
            : storage_(storage), capacity_(capacity)
        {
        }

        bool empty() const { return count_ == 0; }
        std::size_t size() const { return count_; }
        std::size_t capacity() const { return capacity_; }

        // 末尾へ追加する。満杯なら最古を捨ててから追加する。容量 0
        // では保持せず、追加分も捨て件数に入る。
        void push(const BufferedRecord &record)
        {
            if (capacity_ == 0)
            {
                noteDropped();
                return;
            }
            if (count_ == capacity_)
            {
                head_ = (head_ + 1) % capacity_;
                --count_;
                noteDropped();
            }
            storage_[(head_ + count_) % capacity_] = record;
            ++count_;
        }

        // 最古のレコード。空なら nullptr。
        const BufferedRecord *peek() const
        {
            return count_ ? &storage_[head_] : nullptr;
        }

        // 最古を破棄する（再送できたとき）。空でも安全。
        void pop()
        {
            if (!count_) return;
            head_ = (head_ + 1) % capacity_;
            --count_;
        }

        // 再送側で破棄した（期限切れ・サーバーの恒常的な拒否）件数も
        // 捨て件数として同じ勘定に入れる。
        void noteDiscarded() { noteDropped(); }

        // 前回の報告以降に捨てた件数を読み取り、数え直す。
        unsigned takeDropped()
        {
            const unsigned dropped = dropped_;
            dropped_ = 0;
            return dropped;
        }
        // 累計の捨て件数（報告用）。
        unsigned droppedTotal() const { return droppedTotal_; }

    private:
        void noteDropped()
        {
            ++dropped_;
            ++droppedTotal_;
        }

        BufferedRecord *storage_;
        std::size_t capacity_;
        std::size_t head_ = 0;
        std::size_t count_ = 0;
        unsigned dropped_ = 0;
        unsigned droppedTotal_ = 0;
    };
}
