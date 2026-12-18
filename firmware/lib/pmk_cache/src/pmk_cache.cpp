#include "pmk_cache.hpp"
#include <cstdint>

extern "C"
{
    // libnet80211 に実在する確認用関数（固定版SDKで確認済み）。
    bool esp_wifi_skip_supp_pmkcaching(void);
    // Wi-Fi ドライバ内部の状態。先頭アドレスと決まった位置の
    // 1バイトだけを使う。
    extern uint8_t g_ic[];
}

namespace pmk_cache
{
    namespace
    {
        // esp_wifi_skip_supp_pmkcaching() が読むバイトの、g_ic 先頭
        // からのオフセット。espressif32@6.3.2（ESP-IDF 4.4.4）の
        // 実物で確認した値で、他の版では無効かもしれない。
        constexpr uint32_t kSkipPmkCachingOffset = 0x260;
    }

    bool applyDisable()
    {
        g_ic[kSkipPmkCachingOffset] = 1;
        return esp_wifi_skip_supp_pmkcaching();
    }
}
