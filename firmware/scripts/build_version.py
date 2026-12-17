"""ビルド時刻を UTC Unix 秒で渡す。時計を使うソースだけ再コンパイルする。"""
from pathlib import Path
import time

Import("env")

build_dir = Path(env.subst("$BUILD_DIR"))
build_dir.mkdir(parents=True, exist_ok=True)
header = build_dir / "build_version.h"
contents = f"#define BUILD_EPOCH_SECONDS {int(time.time())}LL\n"
if not header.exists() or header.read_text(encoding="ascii") != contents:
    header.write_text(contents, encoding="ascii")
env.Append(CPPPATH=[str(build_dir)])
