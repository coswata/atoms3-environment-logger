#include "device_config.hpp"
#include "ota_password.hpp"

#include <Preferences.h>
#include <mbedtls/x509_crt.h>

#include <cstring>

namespace device_config
{
    static bool isAlnum(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    }

    // [A-Za-z0-9][A-Za-z0-9._-]{0,63}
    static bool validDeviceId(const String &value)
    {
        if (value.isEmpty() || value.length() > 64 || !isAlnum(value.charAt(0)))
        {
            return false;
        }
        for (size_t i = 1; i < value.length(); i++)
        {
            const char c = value.charAt(i);
            if (!isAlnum(c) && c != '.' && c != '_' && c != '-')
            {
                return false;
            }
        }
        return true;
    }

    // ホスト名のみ。スキーム、ポート、パス、空白、制御文字、アンダースコアを
    // 拒否する。ASCII の英数字・ハイフン・ドット（IDN は punycode 前提）。
    static bool validHostname(const String &value)
    {
        if (value.isEmpty() || value.length() > 253)
        {
            return false;
        }
        size_t label_start = 0;
        for (size_t i = 0; i <= value.length(); i++)
        {
            if (i == value.length() || value.charAt(i) == '.')
            {
                const size_t label = i - label_start;
                if (label == 0 || label > 63 || !isAlnum(value.charAt(label_start)) ||
                    !isAlnum(value.charAt(i - 1)))
                {
                    return false;
                }
                label_start = i + 1;
            }
            else if (!isAlnum(value.charAt(i)) && value.charAt(i) != '-')
            {
                return false;
            }
        }
        return true;
    }

    static bool validOtaHostname(const String &value)
    {
        return value.length() >= 1 && value.length() <= 63 && validHostname(value) &&
               value.indexOf('.') < 0;
    }

    // 10進、1..65535、先行ゼロ・符号・空白なし。
    static bool parsePort(const String &value, int &out)
    {
        if (value.isEmpty() || value.length() > 5 || value.charAt(0) == '0')
        {
            return false;
        }
        long port = 0;
        for (size_t i = 0; i < value.length(); i++)
        {
            const char c = value.charAt(i);
            if (c < '0' || c > '9')
            {
                return false;
            }
            port = port * 10 + (c - '0');
        }
        if (port < 1 || port > 65535)
        {
            return false;
        }
        out = (int)port;
        return true;
    }

    // / で始まる印字可能 ASCII。空白、制御文字、?、# を拒否する
    // （timeset で ?mode=timeset を付けるため）。
    static bool validPath(const String &value)
    {
        if (value.isEmpty() || value.charAt(0) != '/')
        {
            return false;
        }
        for (size_t i = 0; i < value.length(); i++)
        {
            const unsigned char c = (unsigned char)value.charAt(i);
            if (c <= 0x20 || c > 0x7E || c == '?' || c == '#')
            {
                return false;
            }
        }
        return true;
    }

    // 証明書として読めない設定も、Wi-Fi を開始する前に拒否する。
    static bool validCaPem(const String &value)
    {
        mbedtls_x509_crt chain;
        mbedtls_x509_crt_init(&chain);
        const int status = mbedtls_x509_crt_parse(
            &chain, reinterpret_cast<const unsigned char *>(value.c_str()), value.length() + 1);
        mbedtls_x509_crt_free(&chain);
        return status == 0;
    }

    static bool parseHmacKey(const String &value, uint8_t key[32])
    {
        if (value.length() != 64)
        {
            return false;
        }
        for (int i = 0; i < 32; i++)
        {
            uint8_t byte = 0;
            for (int j = 0; j < 2; j++)
            {
                const char c = value.charAt(i * 2 + j);
                int digit;
                if (c >= '0' && c <= '9') digit = c - '0';
                else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
                else return false; // 小文字16進のみ
                byte = (uint8_t)(byte * 16 + digit);
            }
            key[i] = byte;
        }
        return true;
    }

    bool load(Config &config)
    {
        Preferences prefs;
        if (!prefs.begin("device", true))
        {
            Serial.println("NVS を開けませんでした");
            return false;
        }
        String name = prefs.getString("name", "");
        String ota_host = prefs.getString("ota_host", "");
        String ota_pass = prefs.getString("ota_pass", "");
        String wifi1_ssid = prefs.getString("wifi1_ssid", "");
        String wifi1_pass = prefs.getString("wifi1_pass", "");
        String srv_host = prefs.getString("srv_host", "");
        String srv_port = prefs.getString("srv_port", "");
        String srv_path = prefs.getString("srv_path", "");
        String srv_ca = prefs.getString("srv_ca", "");
        String hmac_key = prefs.getString("hmac_key", "");
        // 任意キーは存在を確認してから読む。無いキーを読むと Preferences が
        // エラーログを出すため（値は出ないが、正常な端末でも毎回出てしまう）。
        const bool wifi2_present = prefs.isKey("wifi2_ssid") || prefs.isKey("wifi2_pass");
        String wifi2_ssid = prefs.isKey("wifi2_ssid") ? prefs.getString("wifi2_ssid", "") : "";
        String wifi2_pass = prefs.isKey("wifi2_pass") ? prefs.getString("wifi2_pass", "") : "";
        const bool wifi3_present = prefs.isKey("wifi3_ssid") || prefs.isKey("wifi3_pass");
        String wifi3_ssid = prefs.isKey("wifi3_ssid") ? prefs.getString("wifi3_ssid", "") : "";
        String wifi3_pass = prefs.isKey("wifi3_pass") ? prefs.getString("wifi3_pass", "") : "";
        const bool has_ntp = prefs.isKey("ntp_host");
        String ntp_host = has_ntp ? prefs.getString("ntp_host", "") : "";
        prefs.end();

        const struct
        {
            const char *key;
            const String &value;
        } required[] = {
            {"name", name}, {"ota_host", ota_host}, {"ota_pass", ota_pass},
            {"wifi1_ssid", wifi1_ssid}, {"wifi1_pass", wifi1_pass},
            {"srv_host", srv_host}, {"srv_port", srv_port}, {"srv_path", srv_path},
            {"srv_ca", srv_ca}, {"hmac_key", hmac_key},
        };
        bool complete = true;
        for (const auto &item : required)
        {
            if (item.value.isEmpty())
            {
                Serial.printf("端末設定が不足しています: %s\n", item.key);
                complete = false;
            }
        }
        if (!complete)
        {
            return false;
        }

        // wifi2 / wifi3 は任意のペア。片欠けと飛び番は設定エラーとして扱う。
        if (wifi2_present && (wifi2_ssid.isEmpty() || wifi2_pass.isEmpty()))
        {
            Serial.println("端末設定が不足しています: wifi2_ssid / wifi2_pass はペアで必要です");
            return false;
        }
        if (wifi3_present && !wifi2_present)
        {
            Serial.println("端末設定が不正です: wifi3 は wifi2 を設定した場合のみ使えます");
            return false;
        }
        if (wifi3_present && (wifi3_ssid.isEmpty() || wifi3_pass.isEmpty()))
        {
            Serial.println("端末設定が不足しています: wifi3_ssid / wifi3_pass はペアで必要です");
            return false;
        }

        // 形式不正はキー名だけを出して待機へ落とす（接続も送信も繰り返さない）。
        int port = 0;
        uint8_t key[32];
        const struct
        {
            const char *key;
            bool ok;
        } checks[] = {
            {"name", validDeviceId(name)},
            {"ota_host", validOtaHostname(ota_host)},
            {"ota_pass", ota_manager::validPassword(ota_pass)},
            {"srv_host", validHostname(srv_host)},
            {"srv_port", parsePort(srv_port, port)},
            {"srv_path", validPath(srv_path)},
            {"srv_ca", validCaPem(srv_ca)},
            {"hmac_key", parseHmacKey(hmac_key, key)},
            {"ntp_host", !has_ntp || ntp_host == "off" || validHostname(ntp_host)},
        };
        for (const auto &check : checks)
        {
            if (!check.ok)
            {
                Serial.printf("端末設定が不正です: %s\n", check.key);
                return false;
            }
        }
        const String ssids[] = {wifi1_ssid, wifi2_ssid, wifi3_ssid};
        const String passes[] = {wifi1_pass, wifi2_pass, wifi3_pass};
        const char *wifi_keys[] = {"wifi1", "wifi2", "wifi3"};
        const int wifi_count = wifi3_present ? 3 : (wifi2_present ? 2 : 1);
        for (int i = 0; i < wifi_count; i++)
        {
            if (ssids[i].length() > 32 || passes[i].length() < 8 || passes[i].length() > 63)
            {
                Serial.printf("端末設定が不正です: %s\n", wifi_keys[i]);
                return false;
            }
        }

        config.name = name;
        config.ota_hostname = ota_host;
        config.ota_password = ota_pass;
        for (int i = 0; i < wifi_count; i++)
        {
            config.wifi_ssids[i] = ssids[i];
            config.wifi_passwords[i] = passes[i];
        }
        config.wifi_count = wifi_count;
        config.server_host = srv_host;
        config.server_port = port;
        config.server_path = srv_path;
        config.server_ca_pem = srv_ca;
        memcpy(config.hmac_key, key, sizeof(key));
        config.ntp_enabled = !(has_ntp && ntp_host == "off");
        config.ntp_host = config.ntp_enabled ? ntp_host : "";
        Serial.println("端末設定を読みました");
        return true;
    }
}
