"""Flash only the app from a Campus C3 merged firmware artifact."""

import argparse
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path


APP_OFFSET = 0x10000
APP_END = 0x300000


def flash_app(image: Path, port: str) -> None:
    with zipfile.ZipFile(image) as archive:
        names = [name for name in archive.namelist() if Path(name).name == "merged-binary.bin"]
        if len(names) != 1:
            raise ValueError("ZIP 中没有唯一的 merged-binary.bin")
        merged = archive.read(names[0])

    if len(merged) < APP_END or merged[0x8000:0x8002] != b"\xaa\x50" or merged[APP_OFFSET] != 0xE9:
        raise ValueError("固件格式或分区位置不符，已停止刷写")

    with tempfile.TemporaryDirectory(prefix="campus-app-") as directory:
        app = Path(directory) / "app.bin"
        app.write_bytes(merged[APP_OFFSET:APP_END])
        base = [sys.executable, "-m", "esptool", "--chip", "esp32c3", "--port", port]
        subprocess.run(base + ["--after", "no_reset", "write_flash", hex(APP_OFFSET), str(app)], check=True)
        subprocess.run(base + ["verify_flash", hex(APP_OFFSET), str(app)], check=True)

    print("应用程序已更新并校验；Wi-Fi 和饮水机 NVS 配置未被刷写。")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="只更新 ESP32-C3 程序，保留配网和饮水机配置")
    parser.add_argument("--image", required=True, type=Path, help="GitHub Actions 下载的固件 ZIP")
    parser.add_argument("--port", default="COM3", help="ESP32-C3 串口，默认 COM3")
    args = parser.parse_args()
    flash_app(args.image, args.port)
