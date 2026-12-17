#pragma once
#include <Arduino.h>

namespace ota_manager {
// UTF-8 の継続バイトを除き、投入ツールと同じく文字数で判定する。
inline bool validPassword(const String &password) {
    size_t count = 0;
    for (size_t i = 0; i < password.length(); ++i) {
        if ((password[i] & 0xc0) != 0x80) ++count;
    }
    return count >= 12;
}
}
