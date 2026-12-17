"""端末を指定して OTA アップロードするラッパー。

ビルドにはパスワードを渡さず、転送時だけ espota_upload.py に渡す。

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
    env.pop("OTA_PASSWORD", None)
    env.pop("OTA_HOST", None)
    target = "m5stack-atoms3"
    build_dir = PROJECT_ROOT / ".pio/build"
    env["PLATFORMIO_BUILD_DIR"] = str(build_dir)
    result = subprocess.run(
        [sys.executable, "-m", "platformio", "run", "-e", target],
        cwd=PROJECT_ROOT, env=env,
    )
    if result.returncode:
        return result.returncode
    image = build_dir / target / "firmware.bin"
    if not image.is_file():
        raise RuntimeError("OTA 用のファームウェアが見つかりません")

    # upload ターゲットは再ビルドし得るため、転送処理だけを直接呼ぶ。
    result = subprocess.run(
        [sys.executable, "scripts/espota_upload.py", str(image)],
        cwd=PROJECT_ROOT,
        env=dict(env, OTA_HOST=settings["ota_host"], OTA_PASSWORD=settings["ota_pass"]),
    )
    return result.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, RuntimeError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
