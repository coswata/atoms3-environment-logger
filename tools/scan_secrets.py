#!/usr/bin/env python3
"""Git の追跡対象と未追跡の公開候補を確認し、値そのものは表示しない。"""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PATTERNS = {
    "64桁16進": re.compile(rb"(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])", re.I),
    "秘密鍵": re.compile(rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----"),
    "UUID": re.compile(rb"[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}", re.I),
}
PRIVATE_NAME = re.compile(
    r"(?:config(?:\.local)?\.php|\.env(?:\..*)?|\.htpasswd|device\.conf|device_config\.txt|(?:.*\.)?device-settings\.txt|.*\.bin|"
    r"(?:arduino_)?secrets\.h|.*\.(?:key|pem|p12|pfx))$", re.I)

# テスト用の公式イメージ参照1行だけを許可する。
IMAGE_LINES = {
    Path("tests/Dockerfile"): rb"FROM php:8\.3-cli@sha256:[a-f0-9]{64}",
    Path("tests/Dockerfile.apache"): rb"FROM php:8\.3-apache@sha256:[a-f0-9]{64}",
    Path("tests/compose.yaml"): rb"    image: mysql:8\.4@sha256:[a-f0-9]{64}",
    Path("staging/Dockerfile"): rb"FROM php:8\.3-apache@sha256:[a-f0-9]{64}",
    Path("staging/compose.yaml"): rb"    image: mysql:8\.4@sha256:[a-f0-9]{64}",
}


def scan(name, lines):
    # 配布用の空の雛形だけはファイル名を許可する。中身は通常どおり検査する。
    if name.name != ".env.example" and PRIVATE_NAME.fullmatch(name.name):
        yield "実設定または鍵のファイル名"
    for number, line in enumerate(lines, 1):
        if name in IMAGE_LINES and re.fullmatch(IMAGE_LINES[name], line.rstrip(b"\r\n")):
            continue
        for label, pattern in PATTERNS.items():
            if pattern.search(line):
                yield f"{number}行目 {label}"


def main():
    # ローカル専用の無視ファイルは公開対象外。強制追加した場合は追跡側で検出する。
    files = subprocess.check_output(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=ROOT)
    checked = found = 0
    for raw in files.split(b"\0"):
        if not raw:
            continue
        name = Path(raw.decode(errors="surrogateescape"))
        path = ROOT / name
        if path.is_symlink():
            print(f"{name} リンク先は自動検査できません", file=sys.stderr)
            found += 1
            continue
        if not path.exists():
            continue  # 作業ツリーから削除済み
        checked += 1
        with path.open("rb") as lines:
            for reason in scan(name, lines):
                print(f"{name} {reason}", file=sys.stderr)
                found += 1
    print(f"{checked}ファイルを走査、検出{found}件")
    return int(found != 0)


if __name__ == "__main__":
    sys.exit(main())
