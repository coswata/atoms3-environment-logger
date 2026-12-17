"""端末を指定して OTA アップロードするラッパー。

端末ごとの設定ファイルから OTA ホスト名とパスワードを読み、環境変数
（OTA_HOST / OTA_PASSWORD）経由で PlatformIO に渡す。
パスワードは画面に出力しない。

使い方（PlatformIO の penv の python で実行する想定）:
    python tools/ota_upload.py <設定ファイル>
"""

import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from device_settings import load_device_settings

PROJECT_ROOT = Path(__file__).resolve().parents[1]


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1:
        print("使い方: python tools/ota_upload.py <設定ファイル>", file=sys.stderr)
        return 2
    settings = load_device_settings(argv[0])
    env = dict(os.environ)
    env["OTA_HOST"] = settings["ota_host"]
    env["OTA_PASSWORD"] = settings["ota_pass"]
    # platformio.ini の upload_command が使う python（この penv のもの）。
    env["OTA_PYTHON"] = sys.executable
    print(f"OTA 更新先 {settings['ota_host']}.local")
    result = subprocess.run(
        [
            sys.executable,
            "-m",
            "platformio",
            "run",
            "-e",
            "m5stack-atoms3-ota",
            "-t",
            "upload",
        ],
        cwd=PROJECT_ROOT,
        env=env,
    )
    return result.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, RuntimeError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
