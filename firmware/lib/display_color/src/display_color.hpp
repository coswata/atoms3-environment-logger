#pragma once

// 本体画面の背景色。現行スケッチ SGP30_feb27a.ino の getCO2Color と同じ
// 段階なしグラデーションにする（一定値での切り替えは実用性がないため）。
// Arduino に依存しないためホストで実挙動テストできる。

#include <cstdint>

namespace display_color
{
    struct Rgb
    {
        uint8_t r, g, b;
    };

    // 背景色の計算に使う CO2 だけを10ppm刻みに丸める。色が細かく変わって
    // 全描画が頻発するのを防ぐためで、表示する CO2 数値自体は丸めない。
    constexpr int kStepPpm = 10;

    inline int quantize(int ppm)
    {
        return ppm / kStepPpm * kStepPpm;
    }

    inline Rgb co2Color(int ppm)
    {
        if (ppm <= 400)
        {
            return {0, 255, 0};
        }
        if (ppm <= 1000)
        {
            // 緑から黄へ（400〜1000ppm）
            const float ratio = static_cast<float>(ppm - 400) / 600.0f;
            return {static_cast<uint8_t>(255 * ratio), 255, 0};
        }
        if (ppm <= 2000)
        {
            // 黄から赤へ（1000〜2000ppm）
            const float ratio = static_cast<float>(ppm - 1000) / 1000.0f;
            return {255, static_cast<uint8_t>(255 * (1.0f - ratio)), 0};
        }
        return {255, 0, 0};
    }

    // M5.Display.color565 と同じ RGB565 化。
    inline uint16_t color565(Rgb color)
    {
        return static_cast<uint16_t>((color.r & 0xf8) << 8 | (color.g & 0xfc) << 3 | color.b >> 3);
    }

    inline uint16_t co2Color565(int ppm)
    {
        return color565(co2Color(quantize(ppm)));
    }
}
