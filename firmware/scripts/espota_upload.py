"""espota の認証引数はプロセス内だけで組み立て、出力は転送しない。"""
import contextlib
import os
from pathlib import Path
import runpy
import sys


def main():
    host = os.environ.get("OTA_HOST", "")
    password = os.environ.pop("OTA_PASSWORD", "")
    if len(sys.argv) != 2 or not host or len(password) < 12:
        print("tools/ota_upload.py 経由で実行してください", file=sys.stderr)
        return 2
    packages = Path.home() / ".platformio" / "packages"
    espota = packages / "framework-arduinoespressif32/tools/espota.py"
    if not espota.is_file():
        print("espota.py が見つかりません", file=sys.stderr)
        return 1
    sys.argv = [str(espota), "-i", host + ".local", "-p", "3232",
                "--auth=" + password, "-f", sys.argv[1]]
    with open(os.devnull, "w") as sink, contextlib.redirect_stdout(sink), contextlib.redirect_stderr(sink):
        try:
            runpy.run_path(str(espota), run_name="__main__")
            return 0
        except SystemExit as result:
            return 0 if result.code in (None, 0) else 1
        except Exception:
            return 1


if __name__ == "__main__":
    sys.exit(main())
