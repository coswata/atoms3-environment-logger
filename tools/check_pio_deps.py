"""pio pkg list の解決版を platformio.ini の固定版と照合する。"""
import configparser
from pathlib import Path
import re
import sys

LIBRARIES = ("Adafruit BusIO", "M5HAL", "M5Utility")


def check(lines):
    config = configparser.ConfigParser(interpolation=None)
    config.read(Path(__file__).resolve().parents[1] / "firmware/platformio.ini")
    pins = {}
    for spec in config["env:m5stack-atoms3"]["lib_deps"].splitlines():
        name, _, version = spec.partition("@")
        pins[name.split("/")[-1]] = version

    found = {name: set() for name in LIBRARIES}
    for line in lines:
        print(line, end="")
        # ツリーの深さや required の表記に依存せず、先頭の名前と解決版だけを見る。
        match = re.match(r"^\W*([\w -]+?)\s*@\s*(\S+)", line)
        if match and match[1] in found:
            found[match[1]].add(match[2])
    ok = True
    for name, versions in found.items():
        expected = pins.get(name)
        if not expected or versions != {expected}:
            print(f"{name} の固定版 {expected} と解決版 {sorted(versions)} が一致しません", file=sys.stderr)
            ok = False
    return ok


if __name__ == "__main__":
    sys.exit(0 if check(sys.stdin) else 1)
