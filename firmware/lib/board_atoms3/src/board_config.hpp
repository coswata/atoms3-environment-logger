#pragma once
#include <cstdint>

#ifndef ENV_I2C_SDA
#define ENV_I2C_SDA 5
#endif
#ifndef ENV_I2C_SCL
#define ENV_I2C_SCL 6
#endif

namespace board {
constexpr uint8_t sda = ENV_I2C_SDA;
constexpr uint8_t scl = ENV_I2C_SCL;
constexpr uint32_t frequency = 400000;
constexpr uint8_t shtAddress = 0x44;
constexpr uint8_t qmpAddress = 0x70;  // ENV-III 用の L 側
constexpr uint8_t scdAddress = 0x62;
// Adafruit_SGP30::begin はアドレス指定不可。既定 0x58 との一致確認専用。
constexpr uint8_t sgpAddress = 0x58;
}
