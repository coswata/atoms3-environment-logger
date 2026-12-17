#include "ota_manager.hpp"
#include "ota_password.hpp"

#include <ArduinoOTA.h>

namespace ota_manager
{
    void OtaManager::setCredentials(const String &hostname, const String &password)
    {
        hostname_ = hostname;
        password_ = password;
    }

    void OtaManager::begin()
    {
        if (checked_)
        {
            return;
        }
        checked_ = true;

        if (!validPassword(password_))
        {
            Serial.println("[OTA] パスワードが未設定か短すぎるため無効です（12文字以上を設定してください）");
            return;
        }

        ArduinoOTA.setHostname(hostname_.c_str());
        ArduinoOTA.setPassword(password_.c_str());
        ArduinoOTA.onStart([]() { Serial.println("[OTA] 更新を開始します"); });
        ArduinoOTA.onEnd([]() { Serial.println("\n[OTA] 更新が完了しました"); });
        ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
            if (total == 0) return;
            Serial.printf("[OTA] 進捗: %u%%\r", (progress * 100U) / total);
        });
        ArduinoOTA.onError([](ota_error_t error) {
            Serial.printf("[OTA] 更新に失敗しました code=%u\n", error);
        });
        ArduinoOTA.begin();
        started_ = true;
        Serial.println("[OTA] 受付を開始しました hostname=" + hostname_ + ".local");
    }

    void OtaManager::refresh()
    {
        // 回線が切り替わったあと、OTA の受付を新しい接続でやり直す。
        // begin() は初期化済みだと何もしないため、一度 end() してから張り直す。
        if (!started_)
        {
            return;
        }
        ArduinoOTA.end();
        ArduinoOTA.begin();
    }

    void OtaManager::handle()
    {
        if (started_)
        {
            ArduinoOTA.handle();
        }
    }
}
