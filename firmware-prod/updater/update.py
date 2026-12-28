"""Interactive customer USB updater. No web service or provisioning code."""
from pathlib import Path
import sys
import time
from device import Board, devices
from firmware import Release, RELEASE, SIZE, require


def firmware_path(filename=None):
    if filename:
        return Path(filename).resolve()
    base = Path(sys.executable).parent if getattr(sys, "frozen", False) else RELEASE
    local = base / "instrument.bin"
    parent = base.parent / "instrument.bin"
    if local.is_file():
        if parent.is_file():
            print("发现两份固件。默认使用工具旁的文件，若要使用另一份，请将其拖到 BAT 上。")
        return local
    if parent.is_file():
        return parent
    raise ValueError("找不到 instrument.bin。请把固件放在 update-firmware.bat 旁，或将它拖到 BAT 上。")


def select_device():
    while True:
        rows = devices()
        if not rows:
            print("未检测到仪表。请连接原生 USB 数据线并关闭串口监视器。")
        for i, row in enumerate(rows, 1):
            print(f"  {i}.  {row['port']}    USB {row['uid'].upper()}")
        choice = input("输入编号或 COM 端口，R 刷新，直接回车退出 > ").strip().upper()
        if choice in ("", "Q", "0"):
            return None
        if choice == "R":
            continue
        for i, row in enumerate(rows, 1):
            if choice in (str(i), row["port"].upper()):
                return row
        print("未找到该设备，请重新选择。")


def main():
    print("S3 DRIVE  |  USB 仪表固件更新")
    print("仅用于同一密钥批次的已加密仪表。请停稳车辆，关闭串口监视器。")
    args = [arg for arg in sys.argv[1:] if arg]
    check = args[:1] == ["--check"]
    if check:
        args = args[1:]
    require(len(args) <= 1, "请一次选择一份固件。")
    path = firmware_path(*args)
    print("固件文件", path)
    require(path.stat().st_size == SIZE, "请选择厂家提供的 16 MiB 完整加密固件。")
    release = Release.load(path)
    build = release.manifest["build"]
    print("完整性校验通过，构建号", build)
    if check:
        return
    target = select_device()
    if not target:
        print("已退出，未写入设备。")
        return
    print(f"将更新 {target['port']}（USB {target['uid'].upper()}）的程序、图片和语音。")
    print("这将清空设置、配对和标定。确认型号和批次正确，更新期间严禁拔线或断电。")
    if input("输入 Y 并回车开始更新，其他输入取消 > ").strip().upper() != "Y":
        print("已取消，未写入设备。")
        return
    board = Board(**target)
    started = time.monotonic()
    try:
        print("[1/3] 正在核对芯片与加密状态…")
        board.connect()
        print("[2/3] 正在更新整片固件…")
        board.write(release.image, lambda p: print(f"\r写入进度 {p:6.1%}", end="", flush=True))
        print("[3/3] 正在重启，等待仪表确认版本、图片和语音…")
        board.boot(build)
    finally:
        board.close()
    print(f"【更新成功】已确认新版本启动及资源校验通过。总耗时 {time.monotonic()-started:.1f} 秒。")


if __name__ == "__main__":
    if not sys.stdout.isatty():
        sys.stdout.reconfigure(encoding="utf-8")
    try:
        main()
    except (Exception, KeyboardInterrupt) as exc:
        print("\n【未完成】", exc or "操作中断")
        print("若写入中断，请保持供电，核对原设备及固件后重新完整更新。")
        sys.exit(1)
