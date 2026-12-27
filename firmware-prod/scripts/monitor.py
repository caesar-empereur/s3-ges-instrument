"""Open IDF Monitor on a production board without resetting it."""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "updater"))
from device import devices


def main():
    rows = devices()
    if not rows:
        print("未检测到仪表，请连接原生 USB 口。")
        return 1
    for i, row in enumerate(rows, 1):
        print(f"{i}. {row['port']}  USB {row['uid']}")
    choice = "1"
    if len(rows) > 1:
        choice = input("请输入仪表编号或 COM 端口，回车退出 > ").strip().upper()
        if not choice:
            return 0
    for i, row in enumerate(rows, 1):
        if choice in (str(i), row["port"].upper()):
            print("IDF Monitor 启动时不复位。按 Ctrl+] 退出，请勿使用烧录快捷键。", flush=True)
            return subprocess.call([
                sys.executable, "-m", "esp_idf_monitor", "--target", "esp32s3",
                "--no-reset", "--disable-address-decoding", "--port", row["port"],
                "--baud", "115200",
            ])
    print("设备编号或端口无效。")
    return 1


if __name__ == "__main__":
    sys.exit(main())
