"""実機や外部サーバーを使わない契約・投入ツールのテスト。"""
import hashlib
import hmac
import json
import os
from pathlib import Path
import secrets
import ssl
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / "firmware"
sys.path.insert(0, str(FW / "tools"))
import device_settings
import ota_upload
import provision_nvs


class Contract(unittest.TestCase):
    def test_vector(self):
        # API の合成例を読み、統合試験側の独立した署名実装と比較する。
        doc = (ROOT / "docs/api.md").read_text()
        sample = json.loads(doc.split("```json\n")[1].split("\n```")[0])
        body = json.dumps(sample, separators=(",", ":")).encode()
        with tempfile.TemporaryDirectory() as directory:
            test = Path(directory) / "contract"
            subprocess.run(["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror",
                            "-I", FW / "lib/upload_client/src", "-I", FW / "lib/wifi_manager/src",
                            "-I", FW / "lib/i2c_recovery/src", "-I", FW / "lib/reboot_guard/src", "-I", FW / "lib/display_color/src",
                            ROOT / "tests/firmware.cpp", "-o", test], check=True)
            result = subprocess.check_output([test], input=hashlib.sha256(body).hexdigest().encode())
        actual, canonical = result.split(b"\n", 1)
        self.assertEqual(actual, body)
        with patch.dict(os.environ, TEST_KEY=secrets.token_hex(32), TEST_VIEWER="example"):
            from integration import sign
        key = bytes(range(32))
        headers = sign(body, timestamp=1800000001, key=key, nonce="0" * 32)
        self.assertEqual("v1=" + hmac.digest(key, canonical, "sha256").hex(),
                         headers["X-Request-Signature"])


class Settings(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "example.txt"
        cert = next(c for c in ssl.create_default_context().get_ca_certs(binary_form=True)
                    if len(c) < 2800)
        self.path.with_name("ca.pem").write_text(ssl.DER_cert_to_PEM_cert(cert))
        self.settings = dict(name="example-device", ota_host="example-device",
                             ota_pass=secrets.token_hex(16), wifi1_ssid="example",
                             wifi1_pass=secrets.token_hex(8), srv_host="example.com",
                             srv_port="443", srv_path="/env/readings.php",
                             srv_ca_file="ca.pem", hmac_key=secrets.token_hex(32))

    def load(self, extra="", **changes):
        fields = {**self.settings, **changes}
        self.path.write_text("".join(f"{k}={v}\n" for k, v in fields.items()) + extra)
        return device_settings.load_device_settings(self.path)

    def test_csv(self):
        valid = self.load(wifi2_ssid="example2", wifi2_pass="x" * 8, ntp_host="off")
        csv = provision_nvs.generator_csv_text(valid, "ca.pem")
        self.assertIn("device,namespace,,\n", csv)
        self.assertIn("srv_ca,file,string,ca.pem\n", csv)
        self.assertNotIn("srv_ca_file", csv)

    def test_generator(self):
        # 代役で生成先・サイズと標準出力への漏えいを確認する。USB は使わない。
        generator = self.path.with_name("generator.py")
        generator.write_text(
            "from pathlib import Path\nimport sys\n"
            "_, action, csv, image, size = sys.argv\n"
            "assert action == 'generate' and size == '0x5000'\n"
            "print(Path(csv).read_text())\n"
            "Path(image).write_bytes(bytes(int(size, 0)))\n")
        self.load()
        result = subprocess.run([sys.executable, FW / "tools/provision_nvs.py", self.path,
                                 "--gen", generator], capture_output=True, check=True)
        self.assertEqual(self.path.with_suffix(".nvs.bin").stat().st_size, 0x5000)
        for name in ("hmac_key", "ota_pass", "wifi1_pass"):
            self.assertNotIn(self.settings[name].encode(), result.stdout + result.stderr)

    def test_invalid(self):
        for change in (dict(name="_bad"), dict(ota_host="test.local"), dict(ota_pass="短" * 11),
                       dict(wifi1_ssid="a" * 33), dict(wifi1_pass="x" * 7), dict(wifi2_pass="x" * 8),
                       dict(wifi3_ssid="example", wifi3_pass="x" * 8), dict(hmac_key="A" * 64),
                       dict(srv_host="https://example.com"), dict(srv_port="0"), dict(srv_port="65536"),
                       dict(srv_path="/?q"), dict(srv_path="/" * 4000), dict(srv_ca_file="missing"),
                       dict(ntp_host=".invalid"), dict(unknown="1"), dict(extra="name=duplicate"),
                       dict(wifi1_pass="abcde\x00xyz")):
            with self.subTest(key=list(change)), self.assertRaises(ValueError):
                self.load(**change)
        self.path.with_name("ca.pem").write_text("invalid")
        with self.assertRaises(ValueError):
            self.load()

    def test_ota_build(self):
        self.load()
        home = self.path.parent
        image = home / ".pio/build/m5stack-atoms3/firmware.bin"
        image.parent.mkdir(parents=True)
        password = self.settings["ota_pass"]
        calls = []

        def run(args, *, cwd, env):
            self.assertFalse(any(password in arg for arg in args))
            calls.append(args)
            if len(calls) == 1:
                self.assertTrue("OTA_PASSWORD" not in env and "OTA_HOST" not in env)
                self.assertEqual(args[1:], ["-m", "platformio", "run", "-e", "m5stack-atoms3"])
                return subprocess.CompletedProcess(args, build_code)
            self.assertEqual(args[1:], ["scripts/espota_upload.py", str(image)])
            self.assertTrue(env.get("OTA_PASSWORD") == password)
            self.assertTrue(env.get("OTA_HOST") == self.settings["ota_host"])
            return subprocess.CompletedProcess(args, 7)

        with patch.object(ota_upload, "PROJECT_ROOT", home), patch.object(subprocess, "run", run), \
                patch.dict(os.environ, OTA_PASSWORD=secrets.token_hex(16), OTA_HOST="example"):
            build_code = 0
            with self.assertRaises(RuntimeError):
                ota_upload.main([self.path])
            self.assertEqual(len(calls), 1)
            image.touch()
            for build_code in (1, 0):
                calls.clear()
                self.assertEqual(ota_upload.main([self.path]), build_code or 7)
                self.assertEqual(len(calls), 1 if build_code else 2)

    def test_ota_log(self):
        # 本物の espota を呼ばず、引数を出力して異常終了する代役で検査する。
        home = self.path.parent
        script = home / ".platformio/packages/framework-arduinoespressif32/tools/espota.py"
        script.parent.mkdir(parents=True)
        script.write_text("import sys\nprint(sys.argv)\nprint(sys.argv, file=sys.stderr)\nsys.exit(1)")
        password = self.settings["ota_pass"]
        result = subprocess.run([sys.executable, FW / "scripts/espota_upload.py", "dummy.bin"],
                                env=dict(os.environ, HOME=str(home), OTA_HOST="example",
                                         OTA_PASSWORD=password), capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertFalse(password.encode() in result.stdout + result.stderr)
