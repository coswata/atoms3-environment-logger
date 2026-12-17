#pragma once

#include <Arduino.h>

// ArduinoOTA の開始と再開始を担う小さなライブラリ。
// パスワードが12文字未満なら無効として開始しない。
// 回線が切り替わったら refresh() で受付を張り直す必要がある
// （begin() は初期化済みだと何もしないため）。
namespace ota_manager
{
    class OtaManager
    {
    public:
        // 資格情報は、最初の begin() より前に設定すること。
        // begin() の検証は一度きりで、あとから設定し直しても
        // 再検証はしない。
        void setCredentials(const String &hostname, const String &password);
        // 未検証なら検証して開始する。検証済みなら何もしない。
        void begin();
        // 回線の切り替え後に、受付を新しい接続でやり直す。
        void refresh();
        // 開始済みの場合だけ ArduinoOTA.handle() を呼ぶ。
        void handle();
        bool started() const { return started_; }

    private:
        String hostname_;
        String password_;
        bool checked_ = false;
        bool started_ = false;
    };
}
