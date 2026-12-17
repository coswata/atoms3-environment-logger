"""端末設定の NVS 投入ツール（手順は docs/provisioning.md）。

端末ごとの設定ファイルから NVS パーティションイメージ（nvs.bin）を生成し、
--port を指定すると esptool で 0x9000 に書き込む。

使い方（esp-idf-nvs-partition-gen と esptool を入れた python 環境で実行する）:
    pip install esp-idf-nvs-partition-gen esptool
    python tools/provision_nvs.py <設定ファイル> [--out nvs.bin] [--port <serial-port>]

nvs_partition_gen.py は ESP-IDF 公式の生成器を使う。探索順:
  1. --gen で指定されたパス
  2. 環境変数 NVS_PARTITION_GEN
  3. ~/.platformio/packages 以下
  4. pip パッケージ esp-idf-nvs-partition-gen（python -m esp_idf_nvs_partition_gen）

秘密情報は画面に出力しない（キー名とファイルパスだけを出す）。
"""

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from device_settings import ALL_KEYS, load_device_settings, read_ca_pem

NVS_PARTITION_SIZE = "0x5000"
NVS_FLASH_ADDRESS = "0x9000"


def default_image_path(settings_path):
    """生成イメージの既定の出力先。

    端末ごとにファイルを分けるため、設定ファイル名から決める
    （例: example-device.txt → example-device.nvs.bin）。素の nvs.bin という名前だと、
    複数端末で同じフォルダを使うときに上書きされ、どの端末のものか
    分からなくなる。
    """
    path = Path(settings_path).resolve()
    return path.parent / (path.stem + ".nvs.bin")


def generator_csv_text(settings, ca_path=None):
    """ESP-IDF の nvs_partition_gen.py が読む CSV を作る。

    PEM は改行とカンマを含むため通常の CSV 行に本文を書けない。公式の
    ファイル入力（type file、encoding string）で一時ファイルから入れる
    （ESP-IDF v4.4 NVS Partition Generator Utility の CSV 形式）。
    """
    lines = ["key,type,encoding,value", "device,namespace,,"]
    for key in ALL_KEYS:
        if key == "srv_ca_file":
            if ca_path is not None:
                lines.append(f"srv_ca,file,string,{ca_path}")
        elif key in settings:
            lines.append(f"{key},data,string,{settings[key]}")
    return "\n".join(lines) + "\n"


def find_generator(explicit=None):
    """nvs_partition_gen.py のパスを探す。無ければ None。"""
    candidates = []
    if explicit:
        candidates.append(Path(explicit))
    env_path = os.environ.get("NVS_PARTITION_GEN")
    if env_path:
        candidates.append(Path(env_path))
    packages = Path.home() / ".platformio" / "packages"
    if packages.is_dir():
        candidates.extend(sorted(packages.rglob("nvs_partition_gen.py")))
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return None


def run_generator(settings, out_path, explicit=None):
    ca_pem = read_ca_pem(settings)
    with tempfile.TemporaryDirectory() as tmp:
        ca_path = Path(tmp) / "srv_ca.pem"
        ca_path.write_bytes(ca_pem)
        csv_path = Path(tmp) / "nvs.csv"
        csv_path.write_text(generator_csv_text(settings, ca_path), encoding="utf-8")
        image = Path(tmp) / "nvs.bin"
        generator = find_generator(explicit)
        if generator is not None:
            cmd = [
                sys.executable,
                str(generator),
                "generate",
                str(csv_path),
                str(image),
                NVS_PARTITION_SIZE,
            ]
        else:
            cmd = [
                sys.executable,
                "-m",
                "esp_idf_nvs_partition_gen",
                "generate",
                str(csv_path),
                str(image),
                NVS_PARTITION_SIZE,
            ]
        # 外部ツールの出力には値の一部が混ざり得るため転送しない。
        result = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if result.returncode or not image.is_file() or image.stat().st_size != int(NVS_PARTITION_SIZE, 0):
            raise RuntimeError("NVS 生成失敗。生成器、設定値、パーティション容量を確認してください")
        with tempfile.NamedTemporaryFile(dir=out_path.parent, delete=False) as output:
            output.write(image.read_bytes())
        os.replace(output.name, out_path)


def esptool_command():
    """esptool の起動コマンド（リストの先頭部分）を返す。

    実行中の python に esptool モジュールが入っていればそれを使い、
    無ければ PlatformIO のパッケージにある esptool.py を使う。
    """
    probe = subprocess.run(
        [sys.executable, "-c", "import esptool"],
        capture_output=True,
    )
    if probe.returncode == 0:
        return [sys.executable, "-m", "esptool"]
    packages = Path.home() / ".platformio" / "packages"
    if packages.is_dir():
        for candidate in sorted(packages.rglob("esptool.py")):
            return [sys.executable, str(candidate)]
    raise RuntimeError(
        "esptool が見つかりません。pip で esptool を入れるか、PlatformIO の "
        "パッケージがある環境で実行してください"
    )


def flash_nvs(image_path, port):
    cmd = esptool_command() + [
        "--chip",
        "esp32s3",
        "--port",
        port,
        "write_flash",
        NVS_FLASH_ADDRESS,
        str(image_path),
    ]
    result = subprocess.run(cmd)
    if result.returncode != 0:
        raise RuntimeError("esptool での書き込みに失敗しました")


def main(argv=None):
    parser = argparse.ArgumentParser(description="NVS パーティションイメージの生成と投入")
    parser.add_argument("settings", help="端末ごとの設定ファイル（リポジトリ外に置くこと）")
    parser.add_argument("--out", help="出力するイメージのパス（既定: 設定ファイルと同じ場所に <設定ファイル名>.nvs.bin）")
    parser.add_argument("--port", help="指定すると生成後にこのシリアルポートへ書き込む（例: <serial-port>）")
    parser.add_argument("--gen", help="nvs_partition_gen.py のパスを明示する")
    args = parser.parse_args(argv)

    settings = load_device_settings(args.settings)
    out_path = (
        Path(args.out)
        if args.out
        else default_image_path(args.settings)
    )
    if Path(__file__).resolve().parents[2] in out_path.resolve().parents:
        raise ValueError("NVS イメージはリポジトリ外に置いてください")
    if out_path.resolve() in (Path(args.settings).resolve(), Path(settings["srv_ca_file"]).resolve()):
        raise ValueError("入力と出力は別ファイルにしてください")
    run_generator(settings, out_path, args.gen)
    print(f"NVSイメージを生成しました: {out_path} ({out_path.stat().st_size} bytes)")
    print("投入キー: " + ", ".join(settings.keys()))
    print("警告: 投入すると NVS 全体を上書きし、既存の端末設定や他の名前空間のデータも消えます", flush=True)
    if args.port:
        flash_nvs(out_path, args.port)
        print(f"{args.port} の {NVS_FLASH_ADDRESS} に書き込みました")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, RuntimeError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
