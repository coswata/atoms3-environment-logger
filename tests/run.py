#!/usr/bin/env python3
"""リポジトリのテスト専用 Compose 環境を毎回新しく作る。"""
import http.client
import os
from pathlib import Path
import secrets
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent


def main():
    os.chdir(HERE)
    for key in ("TEST_DB_PASSWORD", "TEST_ROOT_PASSWORD", "TEST_VIEWER", "TEST_KEY", "NEXT_KEY"):
        os.environ[key] = secrets.token_hex(32)
    os.environ["COMPOSE_PROJECT_NAME"] = "envtest" + secrets.token_hex(6)
    compose = ["docker", "compose", "-f", "compose.yaml"]
    try:
        subprocess.run(compose + ["up", "-d", "--build", "--wait", "--wait-timeout", "180"], check=True)
        subprocess.run(compose + ["exec", "-T", "web", "sh", "-ec",
                       "find server tests -name '*.php' -print0 | xargs -0 -n1 php -l"], check=True)
        address = subprocess.check_output(compose + ["port", "web", "8080"], text=True).strip()
        os.environ["TEST_ADDRESS"] = address
        apache = subprocess.check_output(compose + ["port", "apache", "80"], text=True).strip()
        os.environ["TEST_APACHE_ADDRESS"] = apache
        deadline = time.monotonic() + 30
        while True:
            conn = http.client.HTTPConnection(address, timeout=3)
            try:
                conn.request("GET", "/readings.php?mode=timeset")
                response = conn.getresponse()
                response.read()
                if response.status != 401:
                    raise RuntimeError(f"時刻同期の応答が不正です ({response.status})")
                break
            except (OSError, http.client.HTTPException):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.2)
            finally:
                conn.close()
        deadline = time.monotonic() + 60
        while True:
            conn = http.client.HTTPConnection(apache, timeout=3)
            try:
                conn.request("GET", "/readings.php?mode=timeset")
                response = conn.getresponse()
                response.read()
                if response.status != 401:
                    raise RuntimeError(f"Apache 経由の時刻同期の応答が不正です ({response.status})")
                break
            except (OSError, http.client.HTTPException):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.2)
            finally:
                conn.close()
        return subprocess.call([sys.executable, "-B", "integration.py", "-v"])
    finally:
        subprocess.run(compose + ["down", "--volumes", "--remove-orphans"], check=True)


if __name__ == "__main__":
    sys.exit(main())
