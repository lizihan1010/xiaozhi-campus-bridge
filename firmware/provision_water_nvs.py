"""Transfer the locally saved water account into the Campus C3 NVS partition."""

import argparse
import csv
import subprocess
import sys
import tempfile
from pathlib import Path


NVS_OFFSET = "0x9000"
NVS_SIZE = 0x4000


def generate_partition(token: str, device: str, output: Path) -> None:
    if not token or not device or not device.isdecimal():
        raise ValueError("请先在电脑端登录并绑定饮水机编号")
    with tempfile.TemporaryDirectory(prefix="campus-water-") as directory:
        csv_path = Path(directory) / "water.csv"
        with csv_path.open("w", encoding="utf-8", newline="") as handle:
            writer = csv.writer(handle, lineterminator="\n")
            writer.writerow(("key", "type", "encoding", "value"))
            writer.writerow(("water798", "namespace", "", ""))
            writer.writerow(("token", "data", "string", token))
            writer.writerow(("device", "data", "string", device))
        subprocess.run(
            [sys.executable, "-m", "esp_idf_nvs_partition_gen", "generate",
             str(csv_path), str(output), hex(NVS_SIZE)],
            check=True,
        )
    if output.stat().st_size != NVS_SIZE:
        raise ValueError("生成的 NVS 分区大小不符")


def main() -> None:
    parser = argparse.ArgumentParser(description="将本机饮水机账号写入 Campus C3 固件")
    parser.add_argument("--port", required=True, help="ESP32-C3 串口，例如 COM3")
    args = parser.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from water_client import load_local

    state = load_local()
    with tempfile.TemporaryDirectory(prefix="campus-water-") as directory:
        image = Path(directory) / "water-nvs.bin"
        generate_partition(state.get("token", ""), state.get("device", ""), image)
        subprocess.run(
            [sys.executable, "-m", "esptool", "--chip", "esp32c3", "--port", args.port,
             "--after", "no_reset",
             "write_flash", NVS_OFFSET, str(image)],
            check=True,
        )
        subprocess.run(
            [sys.executable, "-m", "esptool", "--chip", "esp32c3", "--port", args.port,
             "verify_flash", NVS_OFFSET, str(image)],
            check=True,
        )
    print("饮水机账号和设备编号已写入 ESP32-C3；临时明文文件已删除。")
    print("首次启动新固件仍需在小智配网流程中重新设置 Wi-Fi。")


if __name__ == "__main__":
    main()
