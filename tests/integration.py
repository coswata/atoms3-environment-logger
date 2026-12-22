"""HTTP と実 DB の両側から契約を検証する。"""
import base64
import email.utils
import hashlib
import hmac
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import time
import unittest

COMPOSE = ["docker", "compose", "-f", "compose.yaml"]
DEVICE = "example-device"
# テーブル接頭辞の検証用。空なら従来どおり接頭辞なしで全件を通す。
PREFIX = os.environ.get("TEST_TABLE_PREFIX", "")
_TABLE_NAME = re.compile(r"\b(sensor_readings|sensor_baselines|devices|sensors|events|readings)\b")


def add_prefix(statement):
    """SQL 中のテーブル名だけへ接頭辞を付ける（スキーマ投入にも使う）。"""
    if not PREFIX:
        return statement
    return _TABLE_NAME.sub(lambda match: PREFIX + match.group(1), statement)
KEY = bytes.fromhex(os.environ["TEST_KEY"])
VIEWER = "Basic " + base64.b64encode(("viewer:" + os.environ["TEST_VIEWER"]).encode()).decode()
CODES = {400: "invalid_request", 401: "authentication_failed", 409: "reading_conflict",
         413: "payload_too_large", 415: "unsupported_media_type", 500: "internal_error"}


def sql(statement):
    command = COMPOSE + ["exec", "-T", "db", "sh", "-ec",
                         'MYSQL_PWD="$MYSQL_PASSWORD" exec mysql --default-character-set=utf8mb4 -N -B -utester example']
    output = subprocess.check_output(command, input="SET time_zone='+00:00';\n" + add_prefix(statement), text=True)
    return [line.split("\t") for line in output.splitlines()]


def sample():
    return dict(measured_at=int(time.time()) - 5, sht3x_temp_c100=-155, sht3x_humidity_rh100=5530,
                scd40_temp_c100=2050, scd40_humidity_rh100=5000, scd40_co2_ppm=570,
                qmp6988_temp_c100=1925, qmp6988_pressure_pa=100800, sgp30_tvoc_ppb=88,
                sgp30_eco2_ppm=467, sgp30_raw_h2=65432, sgp30_raw_ethanol=54321, error_flags=0)


def sign(body, device=DEVICE, key=KEY, timestamp=None, nonce=None, resource="readings"):
    stamp = str(int(time.time()) if timestamp is None else timestamp)
    nonce = nonce or secrets.token_hex(16)
    digest = hashlib.sha256(body).hexdigest()
    message = f"environment-{resource}-v1\nPOST\n{resource}\n{device}\n{stamp}\n{nonce}\n{len(body)}\n{digest}\n"
    signature = hmac.digest(key, message.encode("ascii"), "sha256").hex()
    return {"Content-Type": "application/json", "X-Device-Id": device,
            "X-Request-Timestamp": stamp, "X-Request-Nonce": nonce, "X-Request-Signature": "v1=" + signature}


def event_sample():
    return {"occurred_at": int(time.time()) - 30, "event_type": "boot",
            "detail": {"reset_reason": 1, "reset_reason_text": "電源投入",
                       "firmware_version": "1.4.0"}}


_schema_loaded = False


def load_schema():
    global _schema_loaded
    if not _schema_loaded:
        sql(Path("../server/schema.sql").read_text(encoding="utf-8"))
        _schema_loaded = True


class Integration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        load_schema()

    def setUp(self):
        sql("DELETE FROM sensor_readings; DELETE FROM events;"
            " DELETE FROM sensor_baselines; DELETE FROM sensors; DELETE FROM devices;")
        self.row = sample()

    def request(self, path, expected, body=None, headers=None, ok_only=False):
        conn = http.client.HTTPConnection(os.environ["TEST_ADDRESS"], timeout=15)
        try:
            conn.request("GET" if body is None else "POST", path, body, headers or {})
            response = conn.getresponse()
            payload = response.read()
            self.assertEqual(response.status, expected, (path, payload[:240]))
            date = response.getheader("Date")
            dt = email.utils.parsedate_to_datetime(date)
            self.assertEqual(date, email.utils.format_datetime(dt, usegmt=True))
            self.assertLess(abs(time.time() - dt.timestamp()), 60)
            self.assertEqual(response.getheader("Cache-Control"), "no-store")
            if expected == 200 and path == "/index.php":
                return payload.decode()
            self.assertEqual(response.getheader("Content-Type"), "application/json")
            value = json.loads(payload)
            if expected != 200:
                self.assertEqual(set(value), {"error"})
                self.assertEqual(set(value["error"]), {"code", "message"})
                self.assertEqual(value["error"]["code"], CODES[expected])
                self.assertNotRegex(value["error"]["message"], r"SQL|/|Exception|PDO")
            elif body is not None:
                if ok_only:
                    self.assertTrue(value.get("ok"))
                else:
                    self.assertEqual(value, {"ok": True})
            return value
        finally:
            conn.close()

    def post(self, expected=200, row=None, **options):
        body = json.dumps(self.row if row is None else row).encode()
        return self.request("/readings.php", expected, body, sign(body, **options))

    def data(self, query="", expected=200):
        return self.request("/data.php" + query, expected, headers={"Authorization": VIEWER})

    def post_event(self, expected=200, event=None, **options):
        body = json.dumps(event_sample() if event is None else event,
                          ensure_ascii=False).encode()
        return self.request("/events.php", expected, body, sign(body, resource="events", **options))

    def test_boot_event(self):
        """起動イベントの受理・保存・版数更新、同一内容の再送と相違の409"""
        event = event_sample()
        self.post_event(event=event)
        rows = sql("SELECT device_id,UNIX_TIMESTAMP(occurred_at),event_type,detail FROM events")
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][:3], ["1", str(event["occurred_at"]), "boot"])
        self.assertEqual(json.loads(rows[0][3]), event["detail"])
        self.assertEqual(sql("SELECT firmware_version FROM devices"), [["1.4.0"]])
        self.assertIsNotNone(self.data()["last_received_at"])
        # 同じ内容の再送（再署名）は保存し直さない。
        self.post_event(event=event)
        self.assertEqual(sql("SELECT COUNT(*) FROM events"), [["1"]])
        # 同じ起動時刻・種別で内容が違えば409で、版数も更新しない。
        other = event_sample()
        other["occurred_at"] = event["occurred_at"]
        other["detail"] = dict(event["detail"], firmware_version="1.4.1")
        self.post_event(409, event=other)
        self.assertEqual(sql("SELECT firmware_version FROM devices"), [["1.4.0"]])
        # GET は拒否する。
        self.request("/events.php", 400)
        # 認証失敗と形式不正。
        self.post_event(401, event=event, key=secrets.token_bytes(32))
        base = event_sample()
        for bad in (
            dict(base, event_type="reboot"),
            dict(base, occurred_at=int(time.time()) - 86400),
            dict(base, occurred_at=int(time.time()) + 86400),
            {k: v for k, v in base.items() if k != "detail"},
            dict(base, extra=0),
            dict(base, detail=dict(base["detail"], firmware_version="1.4")),
            dict(base, detail=dict(base["detail"], reset_reason=256)),
            dict(base, detail=dict(base["detail"], reset_reason_text="a:b")),
            dict(base, detail={"reset_reason": 1, "reset_reason_text": "電源投入"}),
            dict(base, detail=["boot"]),
        ):
            with self.subTest(bad=bad):
                self.post_event(400, event=bad)

    def post_baseline(self, expected=200, payload=None, **options):
        body = json.dumps({} if payload is None else payload, ensure_ascii=False).encode()
        return self.request("/baseline.php", expected, body,
                            sign(body, resource="baseline", **options), ok_only=True)

    def test_baseline(self):
        """ベースラインの保存判定（3%以上で更新）と配布（7日以内）、認証と形式の拒否"""
        # 未保存なら配らない。
        self.assertIsNone(self.post_baseline()["baseline"])
        # 初回は必ず保存する。
        self.assertTrue(self.post_baseline(
            payload={"eco2_code": 35000, "tvoc_code": 34000})["stored"])
        self.assertEqual(sql("SELECT eco2_code,tvoc_code FROM sensor_baselines"),
                         [["35000", "34000"]])
        got = self.post_baseline()["baseline"]
        self.assertEqual((got["eco2_code"], got["tvoc_code"]), (35000, 34000))
        self.assertLess(abs(time.time() - got["saved_at"]), 120)
        # どちらも3%未満の変化なら保存しない。
        self.assertFalse(self.post_baseline(
            payload={"eco2_code": 35100, "tvoc_code": 34100})["stored"])
        self.assertEqual(sql("SELECT eco2_code,tvoc_code FROM sensor_baselines"),
                         [["35000", "34000"]])
        # 片方だけでも3%以上（35000の3%は1050）変われば組で更新する。
        self.assertTrue(self.post_baseline(
            payload={"eco2_code": 36050, "tvoc_code": 34100})["stored"])
        self.assertEqual(sql("SELECT eco2_code,tvoc_code FROM sensor_baselines"),
                         [["36050", "34100"]])
        # 保存から7日を超えた値は配らず、6日なら配る。
        sql("UPDATE sensor_baselines SET saved_at = UTC_TIMESTAMP() - INTERVAL 8 DAY")
        self.assertIsNone(self.post_baseline()["baseline"])
        sql("UPDATE sensor_baselines SET saved_at = UTC_TIMESTAMP() - INTERVAL 6 DAY")
        self.assertEqual(self.post_baseline()["baseline"]["eco2_code"], 36050)
        # 認証失敗と形式不正。
        self.post_baseline(401, payload={"eco2_code": 1, "tvoc_code": 2},
                           key=secrets.token_bytes(32))
        for bad in ({"eco2_code": 65536, "tvoc_code": 1}, {"eco2_code": 1},
                    {"eco2_code": 1, "tvoc_code": 2, "extra": 0},
                    {"eco2_code": "1", "tvoc_code": 2}, {"fetch": True}, [1, 2]):
            with self.subTest(bad=bad):
                self.post_baseline(400, payload=bad)

    def test_timeset(self):
        """完全一致の時刻合わせだけが401で状態不変"""
        self.request("/readings.php?mode=timeset", 401)
        for query in ("", "?mode=timeset&x=1", "?mode=%74imeset", "?mode=timeset&mode=timeset"):
            self.request("/readings.php" + query, 400)
        self.assertEqual(sql("SELECT * FROM devices"), [])

    def test_storage(self):
        """案B: センサーごとの行へ展開して保存し、互換ビューが旧形式を再現する"""
        self.post()
        row = self.row
        self.assertEqual([r[4] for r in sql("SHOW INDEX FROM sensor_readings")],
                         ["device_id", "sensor_type", "measured_at"])
        self.assertEqual(sql("SELECT sensor_type FROM sensors ORDER BY sensor_type"),
                         [["qmp6988"], ["scd4x"], ["sgp30"], ["sht3x"]])
        stored = sql("SELECT sensor_type,temp_c100,humidity_rh100,co2_ppm,pressure_pa,"
                     "tvoc_ppb,eco2_ppm,error_flags FROM sensor_readings ORDER BY sensor_type")
        self.assertEqual(stored, [
            ["qmp6988", str(row["qmp6988_temp_c100"]), "NULL", "NULL",
             str(row["qmp6988_pressure_pa"]), "NULL", "NULL", "0"],
            ["scd4x", str(row["scd40_temp_c100"]), str(row["scd40_humidity_rh100"]),
             str(row["scd40_co2_ppm"]), "NULL", "NULL", "NULL", "0"],
            ["sgp30", "NULL", "NULL", "NULL", "NULL",
             str(row["sgp30_tvoc_ppb"]), str(row["sgp30_eco2_ppm"]), "0"],
            ["sht3x", str(row["sht3x_temp_c100"]), str(row["sht3x_humidity_rh100"]),
             "NULL", "NULL", "NULL", "NULL", "0"],
        ])
        # 互換ビューは旧列構成で、保存値と UTC の測定時刻をそのまま返す。
        expected = {k: v for k, v in row.items() if "_raw_" not in k}
        columns = [r[0] for r in sql("SHOW COLUMNS FROM readings")]
        self.assertCountEqual(columns, ["device_id", *expected])
        expected["device_id"] = 1
        names = ["UNIX_TIMESTAMP(measured_at)" if c == "measured_at" else c for c in expected]
        self.assertEqual(sql("SELECT " + ",".join(names) + " FROM readings"), [list(map(str, expected.values()))])
        self.assertEqual(sql("SELECT device_id,name FROM devices"), [["1", DEVICE]])

    def test_idempotency(self):
        """同じ署名の再生・再署名・rawのみの変更は1行、保存値の相違は409"""
        body = json.dumps(self.row, indent=2).encode() + b"\n"
        headers = sign(body)
        for _ in range(2):
            self.request("/readings.php", 200, body, headers)
        sql("UPDATE devices SET last_received_at=NULL")
        self.post(row=dict(self.row, sgp30_raw_h2=123))
        self.assertIsNotNone(self.data()["last_received_at"])
        sql("UPDATE devices SET last_received_at=NULL")
        self.post(409, dict(self.row, scd40_co2_ppm=999))
        self.assertEqual(sql("SELECT scd40_co2_ppm FROM readings"), [["570"]])
        self.assertEqual(sql("SELECT last_received_at FROM devices"), [["NULL"]])

    def test_authentication(self):
        """認証失敗の応答は未登録・無効・鍵不備・不正署名・時刻超過で共通"""
        error = self.post(401, key=secrets.token_bytes(32))
        for name in ("unknown", "disabled", "invalid", "empty", "too-many", ".invalid", "a" * 65):
            with self.subTest(device=name):
                self.assertEqual(self.post(401, device=name), error)
        for delta in (-320, 320):
            self.assertEqual(self.post(401, timestamp=int(time.time()) + delta), error)
        self.assertEqual(self.post(401, timestamp="abc"), error)
        self.assertEqual(self.post(401, nonce="Z" * 32), error)
        body = json.dumps(self.row).encode()
        self.assertEqual(self.request("/readings.php", 401, body + b" ", sign(body)), error)
        for name in sign(body):
            if name.startswith("X-"):
                headers = sign(body)
                del headers[name]
                self.assertEqual(self.request("/readings.php", 401, body, headers), error)
        self.assertEqual(self.post(401, nonce="A" * 32), error)
        self.assertEqual(sql("SELECT * FROM devices"), [])

    def test_rotation(self):
        """2本目の鍵でも同じ端末として受理"""
        self.post(key=bytes.fromhex(os.environ["NEXT_KEY"]))
        self.post()
        self.assertEqual(sql("SELECT COUNT(*) FROM readings"), [["1"]])

    def test_invalid_values(self):
        """整数型、上下限、測定時刻と予約ビット"""
        for name, cases in {
            "measured_at": [None, int(time.time()) - 86400, int(time.time()) + 86400],
            "sht3x_temp_c100": ["20", 20.0, True, -4001, 8501],
            "scd40_humidity_rh100": [-1, 10001], "scd40_co2_ppm": [-1, 40001],
            "qmp6988_pressure_pa": [29999, 110001], "sgp30_tvoc_ppb": [-1, 60001],
            "sgp30_eco2_ppm": [-1, 60001], "sgp30_raw_h2": [65536, 1.0],
            "sgp30_raw_ethanol": [-1, False], "error_flags": [None, -1, 32, 64, 128, 256, False],
        }.items():
            for value in cases:
                with self.subTest(field=name, value=value):
                    self.post(400, {**self.row, name: value})

    def test_boundaries(self):
        """値の上下限を含み、署名と測定の許容時刻は別"""
        self.post(row=dict(self.row, measured_at=int(time.time()) - 580, sht3x_temp_c100=-4000,
                           sht3x_humidity_rh100=0, scd40_temp_c100=8500, scd40_humidity_rh100=10000,
                           scd40_co2_ppm=40000, qmp6988_pressure_pa=110000, sgp30_tvoc_ppb=60000,
                           sgp30_eco2_ppm=60000, sgp30_raw_h2=65535, sgp30_raw_ethanol=0),
                  timestamp=int(time.time()) + 290)

    def test_measured_at_window(self):
        """数時間前の測定は受理し、24時間前後は拒否する（バッファ再送の受け付け範囲）"""
        self.post(row=dict(self.row, measured_at=int(time.time()) - 3 * 3600))
        self.assertEqual(sql("SELECT COUNT(*) FROM readings"), [["1"]])
        self.post(400, row=dict(self.row, measured_at=int(time.time()) - 24 * 3600))
        self.post(400, row=dict(self.row, measured_at=int(time.time()) + 24 * 3600))

    def test_structure(self):
        """全項目必須、未知・重複・配列・不正JSON・サイズ超過・別形式を拒否"""
        for name in self.row:
            with self.subTest(missing=name):
                self.post(400, {k: v for k, v in self.row.items() if k != name})
        self.post(400, dict(self.row, extra=0))
        self.post(400, [self.row])
        body = json.dumps(self.row).encode()
        for bad in (b"{", b"null", b'{"error_flags":0,' + body[1:]):
            self.request("/readings.php", 400, bad, sign(bad))
        self.request("/readings.php", 415, body, {**sign(body), "Content-Type": "text/plain"})
        for size, status in [(4097, 413), (4096, 200)]:
            padded = body.ljust(size)
            self.request("/readings.php", status, padded, sign(padded))

    def test_flags(self):
        """失敗ビットとNULLの双方向検査、raw片方の失敗を許容"""
        for flags in (1, 2, 4, 8, 16):
            self.post(400, dict(self.row, error_flags=flags))
        for key in self.row:
            self.post(400, {**self.row, key: None})
        self.post(400, dict(self.row, sht3x_temp_c100=None, error_flags=1))
        self.post(row=dict(self.row, sgp30_raw_ethanol=None, error_flags=16))
        self.post(409, dict(self.row, sgp30_raw_ethanol=1, error_flags=0))
        self.assertEqual(sql("SELECT error_flags,sgp30_tvoc_ppb FROM readings"), [["16", "88"]])

    def test_null_storage(self):
        """全センサー失敗で値はNULLのまま保存"""
        row = dict.fromkeys(self.row)
        row.update(error_flags=31, measured_at=self.row["measured_at"])
        self.post(row=row)
        self.post(row=row)
        self.assertEqual(self.data()["latest"], {k: v for k, v in row.items() if "_raw_" not in k})

    def test_mapping_conflict(self):
        """端末名またはIDが既存行と食い違えば500、書き込みなし"""
        for id_, name in [(1, "other"), (8, DEVICE)]:
            sql(f"DELETE FROM devices; INSERT INTO devices (device_id,name,last_received_at)"
                f" VALUES ({id_},'{name}',NULL)")
            self.post(500)
            self.assertEqual(sql("SELECT * FROM devices"), [[str(id_), name, "NULL", "NULL", "NULL"]])
            self.assertEqual(sql("SELECT * FROM readings"), [])

    def test_unverified_authorization(self):
        """Authorization で PHP_AUTH_USER が設定されても REMOTE_USER なしでは拒否"""
        basic = "Basic " + base64.b64encode(b"unverified:example").decode()
        for path in ("/index.php", "/data.php"):
            self.request(path, 401, headers={"Authorization": basic})

    def test_zero_device_id(self):
        """端末番号0の設定を拒否する"""
        result = subprocess.check_output(COMPOSE + [
            "exec", "-T", "-e", "TEST_ZERO_ID=1", "-e", "REQUEST_METHOD=POST",
            "web", "php", "server/public/readings.php"])
        self.assertEqual(json.loads(result)["error"]["code"], CODES[500])

    def test_viewer(self):
        """未認証の閲覧拒否、空の画面、期間・端末の検証"""
        for path in ("/index.php", "/data.php"):
            self.request(path, 401, headers={"X-Remote-User": "viewer"})
            self.request(path, 401, headers={"Authorization": "Basic " + base64.b64encode(b"viewer:invalid").decode()})
        html = self.request("/index.php", 200, headers={"Authorization": VIEWER})
        self.assertEqual(html.count("<canvas"), 4)
        self.assertIsNone(self.data()["latest"])
        for query in ("?period=1d", "?period[]=7d", "?period=", "?device=unknown", "?device[]=a"):
            self.data(query, 400)

    def test_latest(self):
        """現在値は測定時刻順、最終受信はサーバー時計、既定端末は最小ID"""
        before = int(time.time())
        self.post()
        self.post(row=dict(self.row, measured_at=self.row["measured_at"] - 10, sht3x_temp_c100=350))
        sql("INSERT INTO devices (device_id,name) VALUES (9,'another')")
        result = self.data()
        self.assertEqual(result["device"], DEVICE)
        self.assertEqual(result["timezone"], "UTC")
        self.assertTrue(before - 1 <= result["last_received_at"] <= time.time() + 1)
        self.assertEqual(result["latest"], {k: v for k, v in self.row.items() if "_raw_" not in k})
        self.assertNotIn("raw", json.dumps(result))
        self.assertIsNone(self.data("?device=another")["latest"])

    def check_period(self, period, step, days, age):
        base = (int(time.time()) - age * 3600) // step * step
        # 同一区間の有効2行、欠測1行。次は全欠測、1区間空けて再開。
        values = []
        for offset, temp in [(0, 100), (10, 301), (20, None), (step, None),
                             (3 * step, 500), (-int(days * 86400), 900)]:
            # 欠測行は sht3x の失敗ビットだけを立てる。他センサーは値なしでよい。
            pair = "NULL,NULL,1" if temp is None else f"{temp},5000,0"
            values.append(f"(1,'sht3x',FROM_UNIXTIME({base + offset}),{pair})")
        sql("INSERT INTO devices (device_id,name) VALUES (1,'example-device');"
            "INSERT INTO sensors (device_id,sensor_type) VALUES (1,'sht3x');"
            "INSERT INTO sensor_readings (device_id,sensor_type,measured_at,temp_c100,humidity_rh100,error_flags)"
            " VALUES " + ",".join(values))
        result = self.data("?period=" + period)
        self.assertEqual(result["step"], step)
        self.assertEqual(result["end"] - result["start"] + 1, days * 86400)
        points = result["points"]
        self.assertLessEqual(len(points), days * 86400 // step + 1)
        self.assertEqual([p["bucket"] for p in points], [base, base + step, base + 3 * step])
        self.assertEqual([p["sht3x_temp_c100"] for p in points], [200.5, None, 500])
        self.assertTrue(all(p["scd40_co2_ppm"] is None for p in points))

    def test_6h(self):
        """6時間は1分平均、欠測を除外"""
        self.check_period("6h", 60, 0.25, 3)

    def test_12h(self):
        """12時間は1分平均、欠測を除外"""
        self.check_period("12h", 60, 0.5, 6)

    def test_day(self):
        """24時間は1分平均、欠測を除外"""
        self.check_period("24h", 60, 1, 12)

    def test_week(self):
        """7日は10分平均、欠測を除外"""
        self.check_period("7d", 600, 7, 72)

    def test_month(self):
        """30日は1時間平均、欠測を除外"""
        self.check_period("30d", 3600, 30, 480)

    def test_transport_and_config(self):
        """未設定は500、既定では転送ヘッダーを付けても平文を拒否"""
        for path, status in [("/app/missing.php", 500), ("/app/server/config.example.php", 500),
                             ("/app/tests/tls.php", 400)]:
            response = subprocess.check_output(COMPOSE + [
                "exec", "-T", "-e", "ENV_LOGGER_CONFIG=" + path, "-e", "REQUEST_METHOD=POST",
                "-e", "HTTP_X_FORWARDED_PROTO=https", "web", "php", "server/public/readings.php"])
            self.assertEqual(json.loads(response)["error"]["code"], CODES[status])

    def test_invalid_table_prefix(self):
        """接頭辞に使えない文字を含む設定は500で拒否する"""
        response = subprocess.check_output(COMPOSE + [
            "exec", "-T", "-e", "ENV_LOGGER_CONFIG=/app/tests/badprefix.php",
            "-e", "REQUEST_METHOD=POST", "web", "php", "server/public/readings.php"])
        self.assertEqual(json.loads(response)["error"]["code"], CODES[500])


class ApacheDeployment(unittest.TestCase):
    """実 Apache + mod_php で .htaccess.example の配置例を検証する。"""

    @classmethod
    def setUpClass(cls):
        if "TEST_APACHE_ADDRESS" not in os.environ:
            raise unittest.SkipTest("TEST_APACHE_ADDRESS がありません")
        load_schema()

    def setUp(self):
        sql("DELETE FROM sensor_readings; DELETE FROM events;"
            " DELETE FROM sensor_baselines; DELETE FROM sensors; DELETE FROM devices;")
        self.row = sample()

    def apache(self, path, expected, body=None, headers=None):
        conn = http.client.HTTPConnection(os.environ["TEST_APACHE_ADDRESS"], timeout=15)
        try:
            conn.request("GET" if body is None else "POST", path, body, headers or {})
            response = conn.getresponse()
            payload = response.read()
            self.assertEqual(response.status, expected, (path, payload[:240]))
            return payload
        finally:
            conn.close()

    def test_pages_and_static_require_auth(self):
        """未認証では画面・データ・静的ファイルとも401、認証で開く"""
        for path in ("/index.php", "/data.php", "/dashboard.js", "/style.css"):
            self.apache(path, 401)
        bad = "Basic " + base64.b64encode(b"viewer:invalid").decode()
        self.apache("/index.php", 401, headers={"Authorization": bad})
        html = self.apache("/index.php", 200, headers={"Authorization": VIEWER}).decode()
        self.assertEqual(html.count("<canvas"), 4)
        self.assertIn(b"latest", self.apache("/data.php", 200, headers={"Authorization": VIEWER}))
        self.assertTrue(self.apache("/dashboard.js", 200, headers={"Authorization": VIEWER}))
        self.assertTrue(self.apache("/style.css", 200, headers={"Authorization": VIEWER}))

    def test_events_bypasses_basic(self):
        """events.php も Basic 例外で PHP に届き、署名で認証する"""
        body = json.dumps(event_sample(), ensure_ascii=False).encode()
        result = self.apache("/events.php", 200, body, sign(body, resource="events"))
        self.assertEqual(json.loads(result), {"ok": True})
        self.assertEqual(sql("SELECT COUNT(*) FROM events"), [["1"]])
        self.assertEqual(sql("SELECT firmware_version FROM devices"), [["1.4.0"]])

    def test_baseline_bypasses_basic(self):
        """baseline.php も Basic 例外で PHP に届き、署名で認証する"""
        body = b"{}"
        result = self.apache("/baseline.php", 200, body, sign(body, resource="baseline"))
        self.assertEqual(json.loads(result), {"ok": True, "baseline": None})
        body = json.dumps({"eco2_code": 35000, "tvoc_code": 34000}).encode()
        result = self.apache("/baseline.php", 200, body, sign(body, resource="baseline"))
        self.assertEqual(json.loads(result), {"ok": True, "stored": True})
        self.assertEqual(sql("SELECT COUNT(*) FROM sensor_baselines"), [["1"]])

    def test_readings_bypasses_basic(self):
        """readings.php は Basic 例外でも PHP に届き、署名で認証する"""
        payload = self.apache("/readings.php?mode=timeset", 401)
        self.assertEqual(json.loads(payload)["error"]["code"], CODES[401])
        body = json.dumps(self.row).encode()
        result = self.apache("/readings.php", 200, body, sign(body))
        self.assertEqual(json.loads(result), {"ok": True})
        self.assertEqual(sql("SELECT COUNT(*) FROM readings"), [["1"]])


if __name__ == "__main__":
    unittest.main()
