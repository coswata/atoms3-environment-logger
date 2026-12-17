#pragma once
#include <cmath>
#include <cstdint>
#include <string>

namespace readings {
constexpr int missing = INT32_MIN;
constexpr uint32_t envAge = 3500, scdAge = 7000, sgpAge = 1800;

inline int rounded(double value, int scale, int low, int high) {
    double n = (std::round)(value * scale);
    return n >= low && n <= high ? static_cast<int>(n) : missing;
}

struct Group {
    int first = missing, second = missing, third = missing;
    uint32_t at = 0;

    bool set(uint32_t now, int a, int b, int c = 0) {
        if (a == missing || b == missing || c == missing) {
            clear();
            return false;
        }
        at = now;
        first = a;
        second = b;
        third = c;
        return true;
    }
    void clear() { *this = Group(); }
    bool valid() const { return first != missing && second != missing; }
    void expire(uint32_t now, uint32_t limit) {
        if (now - at > limit) clear();
    }
};

struct Sample {
    Group sht, qmp, scd, iaq, raw;

    void expire(uint32_t now) {
        sht.expire(now, envAge);
        qmp.expire(now, envAge);
        scd.expire(now, scdAge);
        iaq.expire(now, sgpAge);
        raw.expire(now, sgpAge);
    }

    int flags() const {
        return (!sht.valid() << 0) | (!qmp.valid() << 1) | (!scd.valid() << 2)
             | (!iaq.valid() << 3) | (!raw.valid() << 4);
    }

    std::string json(int64_t measuredAt) const {
        std::string out = "{\"measured_at\":" + std::to_string(measuredAt);
        auto field = [&](const char *name, int value) {
            out += ",\"";
            out += name;
            out += "\":";
            out += value == missing ? "null" : std::to_string(value);
        };
        field("sht3x_temp_c100", sht.first);
        field("sht3x_humidity_rh100", sht.second);
        field("qmp6988_temp_c100", qmp.first);
        field("qmp6988_pressure_pa", qmp.second);
        field("scd40_temp_c100", scd.first);
        field("scd40_humidity_rh100", scd.second);
        field("scd40_co2_ppm", scd.third);
        field("sgp30_tvoc_ppb", iaq.first);
        field("sgp30_eco2_ppm", iaq.second);
        field("sgp30_raw_h2", raw.first);
        field("sgp30_raw_ethanol", raw.second);
        field("error_flags", flags());
        return out + "}";
    }
};
}
