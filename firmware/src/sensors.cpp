#include "sensors.hpp"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_SGP30.h>
#include <M5UnitENV.h>
#include <board_config.hpp>
#include <i2c_recovery.hpp>
#include <reboot_guard.hpp>

namespace sensors {
namespace {
using namespace board;
using readings::rounded;
using readings::Group;
static_assert(sgpAddress == SGP30_I2CADDR_DEFAULT, "SGP30 has a fixed address");

SHT3X sht;
QMP6988 qmp;
SCD4X scd;
Adafruit_SGP30 sgp;
readings::Sample current;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// I2C はこのタスクだけが操作する。公開中の値は失敗した時点で消す。
void publish(Group &target, const Group &value) {
    portENTER_CRITICAL(&lock);
    target = value;
    portEXIT_CRITICAL(&lock);
}

struct Device {
    bool active = false, waiting = false;
    uint32_t stopped = 0;
    int failures = 0;

    bool canBegin() const { return !waiting || millis() - stopped >= 15000; }
    void begin(bool ok) {
        active = ok;
        failures = 0;
        waiting = !ok;
        stopped = millis();
    }
    void result(bool ok) {
        if (ok) failures = 0;
        else if (++failures >= 3) begin(false);
    }
    // バス復帰後、次の周期から直ちに初期化し直すためのリセット。
    void reset() {
        active = waiting = false;
        failures = 0;
    }
} shtState, qmpState, scdState, sgpState;

// SCD4X の停止待ちの状態。バス復帰時に measureScd の外から戻すため外に置く。
bool scdStopping = false, scdAddressed = false;
uint32_t scdStarted = 0;
i2c_recovery::Tracker recovery;
i2c_recovery::Escalation i2cEscalation;

// バス復帰: SDA が Low のままなら SCL を最大9回切り替えて相手に送信を
// 終えさせ、STOP 条件を作ってから Wire を再開し、全センサーを
// 未初期化に戻す。再初期化で SGP30 の IAQ アルゴリズムとベースラインは
// 初期化され、eCO2・TVOC は初期値から再び学習が始まる。SCD4X の
// 自動自己校正の設定はセンサー側に保持され、失われない。
void recoverBus() {
    Wire.end();
    pinMode(scl, INPUT_PULLUP);
    pinMode(sda, INPUT_PULLUP);
    delayMicroseconds(5);
    if (digitalRead(sda) == LOW) {
        for (int i = 0; i < 9 && digitalRead(sda) == LOW; ++i) {
            pinMode(scl, OUTPUT);
            digitalWrite(scl, LOW);
            delayMicroseconds(5);
            pinMode(scl, INPUT_PULLUP);
            delayMicroseconds(5);
        }
    }
    // STOP 条件: SCL が High の間に SDA を Low から High へ。
    pinMode(sda, OUTPUT);
    digitalWrite(sda, LOW);
    delayMicroseconds(5);
    pinMode(scl, INPUT_PULLUP);
    delayMicroseconds(5);
    pinMode(sda, INPUT_PULLUP);
    delayMicroseconds(5);
    Wire.begin(static_cast<int>(sda), scl, frequency);
    shtState.reset();
    qmpState.reset();
    scdState.reset();
    sgpState.reset();
    scdStopping = scdAddressed = false;
    Serial.println("I2C バス復帰を試行しました");
}

// SHT3X::update() は受信バイト数と CRC を検証しない。
// M5Unit-ENV の unit_SHT30 にある高精度単発測定を使い、両方を確認する。
Group readSht() {
    Group value;
    const uint8_t command[] = {0x24, 0x00};
    Wire.beginTransmission(shtAddress);
    Wire.write(command, sizeof(command));
    if (Wire.endTransmission() != 0) return value;
    delay(16);
    uint8_t data[6];
    if (Wire.requestFrom(shtAddress, static_cast<uint8_t>(sizeof(data))) != sizeof(data))
        return value;
    for (auto &byte : data) byte = Wire.read();
    // 同じ Sensirion CRC-8 (初期値 FF、多項式 31)。
    if (scd.computeCRC8(data, 2) != data[2] || scd.computeCRC8(data + 3, 2) != data[5])
        return value;
    const double t = -45 + 175.0 * (data[0] * 256 + data[1]) / 65535;
    const double rh = 100.0 * (data[3] * 256 + data[4]) / 65535;
    value.set(millis(), rounded(t, 100, -4000, 8500), rounded(rh, 100, 0, 10000));
    return value;
}

Group readQmp() {
    Group value;
    // 1.7.4 の update は常に true。通信失敗時の 0 Pa は範囲で弾く。
    if (qmp.update())
        value.set(millis(), rounded(qmp.cTemp, 100, -4000, 8500),
                  rounded(qmp.pressure, 1, 30000, 110000));
    return value;
}

void measureEnv() {
    if (!shtState.active && shtState.canBegin())
        shtState.begin(sht.begin(&Wire, shtAddress, sda, scl, frequency));
    if (shtState.active) {
        const Group value = readSht();
        publish(current.sht, value);
        shtState.result(value.valid());
    }
    if (!qmpState.active && qmpState.canBegin())
        qmpState.begin(qmp.begin(&Wire, qmpAddress, sda, scl, frequency));
    if (qmpState.active) {
        Group value = readQmp();
        // 真の 0℃ と温度の通信失敗は区別できない。再読失敗なら最初の組を残す。
        if (value.valid() && qmp.cTemp == 0) {
            const Group second = readQmp();
            if (second.valid()) value = qmp.cTemp == 0 ? second : Group();
        }
        publish(current.qmp, value);
        qmpState.result(value.valid());
    }
}

void measureScd() {
    if (!scdState.active) {
        if (!scdState.canBegin()) return;
        // 電源を維持した再起動にも対応。begin 内の停止待ち 500ms を
        // 次のセンサー周期までの待ちに置き換える。初回は _addr が未設定。
        if (!scdStopping) {
            if (scdAddressed) {
                scdStopping = scd.stopPeriodicMeasurement(0);
            } else {
                Wire.beginTransmission(scdAddress);
                Wire.write(SCD4x_COMMAND_STOP_PERIODIC_MEASUREMENT >> 8);
                Wire.write(SCD4x_COMMAND_STOP_PERIODIC_MEASUREMENT & 0xff);
                scdStopping = Wire.endTransmission() == 0;
            }
            scdStarted = millis();
            if (!scdStopping) scdState.begin(false);
            return;
        }
        if (millis() - scdStarted < 500) return;
        scdStopping = false;
        scdAddressed = true;
        scdState.begin(scd.begin(&Wire, scdAddress, sda, scl, frequency,
                                 true, true, true, false));
        scdStarted = millis();
        return;
    }

    uint16_t status = 0;
    Group value;
    if (scd.readRegister(SCD4x_COMMAND_GET_DATA_READY_STATUS, &status)) {
        if (!(status & 0x07ff)) {
            // 正常な更新待ちと、更新が途絶えた場合を区別する。
            if (millis() - scdStarted <= readings::scdAge) return;
        } else if (scd.update()) {
            scdStarted = millis();
            value.set(scdStarted, rounded(scd.getTemperature(), 100, -4000, 8500),
                      rounded(scd.getHumidity(), 100, 0, 10000),
                      rounded(scd.getCO2(), 1, 0, 40000));
        }
    }
    publish(current.scd, value);
    scdState.result(value.valid());
}

uint32_t absoluteHumidity(const Group &env) {
    if (!env.valid()) return 0;
    // Sensirion の近似式（Adafruit SGP30 の sgp30test 参照）。mg/m³。
    const double t = env.first / 100.0;
    const double rh = env.second / 10000.0;
    double mg = 216700 * rh * 6.112 * std::exp(17.62 * t / (243.12 + t)) / (273.15 + t);
    return mg < 256000 ? static_cast<uint32_t>((std::round)(mg)) : 0;
}

void measureGas() {
    if (!sgpState.active && sgpState.canBegin()) sgpState.begin(sgp.begin(&Wire));
    if (!sgpState.active) return;
    Group iaq, raw;
    if (sgp.IAQmeasure()) {
        iaq.set(millis(), rounded(sgp.TVOC, 1, 0, 60000), rounded(sgp.eCO2, 1, 0, 60000));
    }
    publish(current.iaq, iaq);
    if (sgp.IAQmeasureRaw()) raw.set(millis(), sgp.rawH2, sgp.rawEthanol);
    publish(current.raw, raw);
    sgpState.result(iaq.valid());

    // raw だけが連続失敗したら IAQ アルゴリズムをリセットせずバスを再初期化。
    static unsigned rawFailures = 0;
    static uint32_t lastRetry = 0;
    if (raw.valid() || !iaq.valid()) rawFailures = 0;
    else if (++rawFailures >= 3 && millis() - lastRetry >= 15000) {
        lastRetry = millis();
        rawFailures = 0;
        sgp.begin(&Wire, false);
    }
}
}

readings::Sample latest() {
    portENTER_CRITICAL(&lock);
    current.expire(millis());
    auto copy = current;
    portEXIT_CRITICAL(&lock);
    return copy;
}

void run(void *) {
    Wire.begin(static_cast<int>(sda), scl, frequency);
    uint32_t next = millis();
    bool envDue = true;
    for (;;) {
        if (static_cast<int32_t>(millis() - next) < 0) {
            delay(1);
            continue;
        }
        next += 1000;
        measureGas();
        measureScd();
        if (envDue) measureEnv();
        envDue = !envDue;
        // 全グループの失敗が続いたらバス固着を疑い、復帰を試す。
        // 復帰できない周期は欠測のまま送らない。復帰を試しても
        // 失敗が続く場合は、再起動へ格上げする（頻度上限つき）。
        const bool allFailed = latest().flags() == 31;
        if (!allFailed) i2cEscalation.noteSuccess();
        if (recovery.note(allFailed, millis())) {
            recoverBus();
            if (i2cEscalation.noteAttempt())
                reboot_guard::requestReboot("I2Cバス固着");
        }
        // 次の IAQ 用。SHT3X が無効なら 0 で前回の補正を解除する。
        if (sgpState.active) sgp.setHumidity(absoluteHumidity(latest().sht));
        if (static_cast<int32_t>(millis() - next) >= 0) next = millis() + 1000;
    }
}
}
