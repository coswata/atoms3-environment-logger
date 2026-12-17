"""端末ごとの設定ファイル（key=value 形式）を読み込む共通処理。

設定ファイルは秘密情報を含むため、リポジトリの外に置くこと。
形式は1行に1項目で、# から始まる行と空行は無視する。

WiFi は優先順に最大3組。wifi1 が必須、wifi2 / wifi3 は任意のペアで、
飛び番（wifi2 なしで wifi3 だけ）は不可。

値は表示・ログに出さないこと（呼び出し側の責任）。
"""

import re
import ssl
from pathlib import Path

REQUIRED_KEYS = (
    "name", "ota_host", "ota_pass", "wifi1_ssid", "wifi1_pass",
    "srv_host", "srv_port", "srv_path", "srv_ca_file", "hmac_key",
)
WIFI_PAIRS = (("wifi2_ssid", "wifi2_pass"), ("wifi3_ssid", "wifi3_pass"))
OPTIONAL_KEYS = ("ntp_host",)
ALL_KEYS = (
    REQUIRED_KEYS
    + tuple(key for pair in WIFI_PAIRS for key in pair)
    + OPTIONAL_KEYS
)
# 設定ファイルの srv_ca_file は NVS キー srv_ca へファイル入力で入れる。

# ファーム側の制約（OTA ホスト名の形式は scripts/ota_upload_port.py と同じ）。
OTA_HOST_PATTERN = re.compile(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\Z")
OTA_PASS_MIN_LENGTH = 12  # これ未満だとファームが OTA を開始しない
WIFI_SSID_MAX_BYTES = 32
WIFI_PASS_MIN_LENGTH = 8
WIFI_PASS_MAX_LENGTH = 63
DEVICE_ID_PATTERN = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}\Z")
LABEL = r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?"
HOSTNAME_PATTERN = re.compile(rf"{LABEL}(?:\.{LABEL})*\Z")
HMAC_KEY_PATTERN = re.compile(r"[0-9a-f]{64}\Z")
# ESP-IDF の NVS 文字列上限は NUL 終端を含め 4000 バイト
# （docs.espressif.com NVS Programming Guide、v4.4 系でも同じ）。
# 断片化で実際に入る大きさは下がり得るため、実機受理は別に確認する。
NVS_STRING_MAX_BYTES = 3999


def _valid_hostname(value):
    return len(value) <= 253 and HOSTNAME_PATTERN.fullmatch(value) is not None


def read_ca_pem(settings):
    """投入に使うバイト列自体を検証する。"""
    ca_path = Path(settings["srv_ca_file"])
    try:
        pem = ca_path.read_bytes()
    except OSError:
        raise ValueError("srv_ca_file を読めません") from None
    if not pem or len(pem) > NVS_STRING_MAX_BYTES:
        raise ValueError(
            f"srv_ca は NVS 文字列上限（{NVS_STRING_MAX_BYTES}バイト）以内にしてください"
        )
    try:
        text = pem.decode("ascii")
    except UnicodeDecodeError:
        raise ValueError("srv_ca_file は ASCII の PEM にしてください") from None
    if "\x00" in text:
        raise ValueError("srv_ca_file に NUL は使えません")
    block = r"-----BEGIN CERTIFICATE-----\s+[a-zA-Z0-9+/=\s]+-----END CERTIFICATE-----"
    if not re.fullmatch(rf"\s*(?:{block}\s*)+", text):
        raise ValueError("srv_ca_file は証明書の PEM のみ指定できます")
    try:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        for certificate in re.findall(block, text):
            context.load_verify_locations(cadata=certificate)
    except ssl.SSLError:
        raise ValueError("srv_ca_file の証明書が不正です") from None
    return pem


def _validate_values(settings, path):
    """ファーム側の制約を投入前にも検査する。"""
    if not DEVICE_ID_PATTERN.fullmatch(settings["name"]):
        raise ValueError(f"{path}: name は端末ID形式にしてください")
    if not _valid_hostname(settings["srv_host"]):
        raise ValueError(f"{path}: srv_host はホスト名のみにしてください（スキーム・ポート・パス不可）")
    port = settings["srv_port"]
    if not re.fullmatch(r"[1-9][0-9]{0,4}", port) or not 1 <= int(port) <= 65535:
        raise ValueError(f"{path}: srv_port は 1〜65535 の10進にしてください")
    srv_path = settings["srv_path"]
    if (
        not srv_path.startswith("/")
        or any(not 0x21 <= ord(c) <= 0x7E or c in "?#" for c in srv_path)
    ):
        raise ValueError(f"{path}: srv_path は / で始まる印字可能ASCII（空白・?・# 不可）にしてください")
    if not HMAC_KEY_PATTERN.fullmatch(settings["hmac_key"]):
        raise ValueError(f"{path}: hmac_key は小文字16進64文字にしてください")
    if "ntp_host" in settings and settings["ntp_host"] != "off" and not _valid_hostname(settings["ntp_host"]):
        raise ValueError(f"{path}: ntp_host は off かホスト名にしてください")
    ca_path = Path(settings["srv_ca_file"])
    if not ca_path.is_absolute():
        settings["srv_ca_file"] = str(Path(path).resolve().parent / ca_path)
    read_ca_pem(settings)
    if not OTA_HOST_PATTERN.fullmatch(settings["ota_host"]):
        raise ValueError(
            f"{path}: ota_host の形式が不正です（英数字とハイフンで1〜63文字、先頭と末尾は英数字）"
        )
    if len(settings["ota_pass"]) < OTA_PASS_MIN_LENGTH:
        raise ValueError(
            f"{path}: ota_pass は{OTA_PASS_MIN_LENGTH}文字以上にしてください"
            "（短いとファームが OTA を開始しません）"
        )
    for ssid_key, pass_key in (("wifi1_ssid", "wifi1_pass"),) + WIFI_PAIRS:
        if ssid_key not in settings:
            continue
        if len(settings[ssid_key].encode("utf-8")) > WIFI_SSID_MAX_BYTES:
            raise ValueError(
                f"{path}: {ssid_key} は{WIFI_SSID_MAX_BYTES}バイト以内にしてください"
            )
        # ファームはバイト数で見るため、文字数ではなくバイト数で弾く。
        pass_length = len(settings[pass_key].encode("utf-8"))
        if not WIFI_PASS_MIN_LENGTH <= pass_length <= WIFI_PASS_MAX_LENGTH:
            raise ValueError(
                f"{path}: {pass_key} は{WIFI_PASS_MIN_LENGTH}〜{WIFI_PASS_MAX_LENGTH}バイトにしてください"
            )


def load_device_settings(path):
    """設定ファイルを読み、必須キーがそろった dict を返す。

    必須キーの不足、未知のキー、値にカンマや改行が含まれる場合は ValueError。
    """
    if Path(__file__).resolve().parents[2] in Path(path).resolve().parents:
        raise ValueError("実設定ファイルはリポジトリ外に置いてください")
    settings = {}
    for lineno, raw in enumerate(
        Path(path).read_text(encoding="utf-8").splitlines(), start=1
    ):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise ValueError(f"{path}:{lineno}: key=value の形式ではありません")
        key, value = line.split("=", 1)
        key = key.strip()
        value = value.strip()
        if key not in ALL_KEYS:
            raise ValueError(f"{path}:{lineno}: 未知のキーです")
        if key in settings:
            raise ValueError(f"{path}:{lineno}: キーが重複しています: {key}")
        if not value:
            raise ValueError(f"{path}:{lineno}: 値が空です: {key}")
        if "," in value or "\n" in value or "\r" in value:
            raise ValueError(f"{path}:{lineno}: 値にカンマや改行は使えません: {key}")
        if "\x00" in value or len(value.encode("utf-8")) > NVS_STRING_MAX_BYTES:
            raise ValueError(f"{path}:{lineno}: NUL または長すぎる値です: {key}")
        settings[key] = value
    missing = [key for key in REQUIRED_KEYS if key not in settings]
    if missing:
        raise ValueError(f"{path}: 必須キーが不足しています: {', '.join(missing)}")
    previous_pair_present = True
    for ssid_key, pass_key in WIFI_PAIRS:
        pair_present = ssid_key in settings or pass_key in settings
        if pair_present and not previous_pair_present:
            raise ValueError(
                f"{path}: {ssid_key} は前の優先順位の WiFi を指定した場合のみ使えます"
            )
        if pair_present and (ssid_key not in settings or pass_key not in settings):
            raise ValueError(
                f"{path}: {ssid_key} と {pass_key} はペアで指定してください"
            )
        previous_pair_present = pair_present
    ordered = {key: settings[key] for key in ALL_KEYS if key in settings}
    _validate_values(ordered, path)
    return ordered
