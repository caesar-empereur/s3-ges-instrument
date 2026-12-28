"""First provisioning only. Default execution is offline."""
import argparse
import gc
import hashlib
import json
import sys
from pathlib import Path
import tempfile
import time

import espefuse
import esptool
import serial
from package import assemble, FLASH, IMAGE, Release, require
from device import Board, devices

FLAGS = ("DIS_DOWNLOAD_ICACHE", "DIS_DOWNLOAD_DCACHE", "DIS_PAD_JTAG", "DIS_DIRECT_BOOT",
         "DIS_USB_JTAG", "DIS_DOWNLOAD_MANUAL_ENCRYPT", "ENABLE_SECURITY_DOWNLOAD")


def burn_args(path):
    args = ["burn_key", "BLOCK_KEY0", str(path), "XTS_AES_128_KEY",
            "burn_efuse", "SPI_BOOT_CRYPT_CNT", "7"]
    for flag in FLAGS:
        args.extend([flag, "1"])
    return args + ["write_protect_efuse", "DIS_ICACHE"]


def preflight(fields):
    for name in ("BLOCK_KEY0", "KEY_PURPOSE_0", "SPI_BOOT_CRYPT_CNT", *FLAGS):
        field = fields[name]
        require(field["readable"] and field["writeable"] and int(field["raw_value"],16)==0,
                "非空或受保护的 eFuse，停止 " + name)
    for i in range(1,6):
        require(fields[f"KEY_PURPOSE_{i}"]["value"] == "USER", "已有其他密钥用途，停止")
    for name in ("SECURE_BOOT_EN", "DIS_DOWNLOAD_MODE", "DIS_USB_SERIAL_JTAG_DOWNLOAD_MODE"):
        require(int(fields[name]["raw_value"],16)==0, "下载或安全状态异常 " + name)


def burn_once(board, *, batch_confirmed=False):
    try:
        flags = ["--do-not-confirm"] if batch_confirmed else []
        espefuse.main(["--chip","esp32s3",*flags,*burn_args(FLASH)], esp=board.esp)
    except SystemExit as exc:
        # espefuse 4.12 reconnects on a NEW handle and exits(0) on secure download.
        # The caller's original, now closed handle cannot be used for a reset.
        if exc.code != 0:
            raise
    finally:
        board.esp._port.close()
        board.esp = None
    # Release the internal connection retained by espefuse's cyclic objects.
    gc.collect()


def verify_board(board, build):
    """Read ROM security status and check the boot message. Never program anything."""
    for attempt in range(6):
        board.port = board.find()
        try:
            board.esp = esptool.detect_chip(port=board.port, connect_attempts=3)
            break
        except serial.SerialException:
            if attempt == 5:
                raise
            time.sleep(.5)
    chip = board.esp
    require(chip.CHIP_NAME == "ESP32-S3" and chip.secure_download_mode,
            "未确认 ESP32-S3 安全下载模式")
    info = chip.get_security_info()
    require(info["flash_crypt_cnt"] == 7 and info["key_purposes"][0] == 4
            and not info["parsed_flags"]["SECURE_BOOT_EN"], "芯片加密配置与量产配置不符")
    print("已确认 Flash 加密、密钥槽用途和安全下载模式。正在核对启动版本及资源。")
    board.boot(build)
    print("【验证成功】仪表已启动，固件版本和资源校验通过。")


def match_device(rows, choice):
    choice = choice.strip().upper()
    matches = [(i, row) for i, row in enumerate(rows, 1)
               if choice in (str(i), row["port"].upper())]
    return matches[0] if len(matches) == 1 else None


def confirm_write(board, number):
    # Use the original list number. Never resolve it against a reordered USB list.
    print(f"目标 {number}. {board.port}   USB 序列号 {board.uid}")
    choice = input(f"输入 {board.port} 或 {number} 确认整片写入，直接回车取消 > ").strip().upper()
    if choice not in (board.port.upper(), str(number), board.uid.upper()):
        return False
    require([r["uid"] for r in devices() if r["port"].upper() == board.port.upper()] == [board.uid],
            "设备已拔出或端口对应的仪表已变化，已停止写入")
    return True


def provision(board, release, key, number, *, batch_confirmed=False, report=None):
    board.connect(factory=True)
    esp = board.esp
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/"state.json"
        espefuse.main(["--chip","esp32s3","summary","--format","json","--file",str(path)], esp=esp)
        preflight(json.loads(path.read_text()))
    print("将清空整片 Flash，永久烧入共享密钥、锁定加密、关闭 JTAG 并开启安全下载。")
    print("请确认已备份 flash.key 并接通稳定电源。")
    if not batch_confirmed and not confirm_write(board, number):
        print("已取消，未写入固件或密钥。")
        return
    print("[1/3] 正在高速写入整片固件，请勿断电。")
    check_identity(board)
    def progress(p):
        if report:
            report(f"Flash {p:.0%}")
        else:
            print(f"\rFlash {p:.1%}",end="",flush=True)
    board.write(release.image, progress, factory=True)
    # Re-enter ROM after the RAM stub. Recheck the USB identity and MAC
    # before verifying the entire flash and allowing any eFuse writes.
    board.esp._port.close()
    board.esp = None
    board.port = board.find()
    board.connect(factory=True)
    esp = board.esp
    print("正在核对全片数据，包括已擦除区域。")
    if report:
        report("核对整片 Flash")
    require(esp.flash_md5sum(0,len(release.image))==hashlib.md5(release.image).hexdigest(),
            "写入校验失败，未烧 eFuse")
    require(FLASH.read_bytes()==key and bytes(esp.read_mac()).hex()==board.uid, "密钥或目标变化")
    # Keep the same serial connection. espefuse also requires its own BURN confirmation.
    check_identity(board)
    if report:
        report("永久写入 eFuse，请勿断电")
    else:
        print("[2/3] 密文已写入并校验通过。请按提示输入 BURN 永久写入密钥及安全位。")
    print("如果此时退出，新板尚不能启动这份加密固件。")
    burn_once(board, batch_confirmed=batch_confirmed)
    if report:
        report("核对安全状态、启动版本及资源")
    print("[3/3] eFuse 工具已结束。正在重新连接并检查新固件。")
    try:
        verify_board(board, release.manifest["build"])
    except Exception as exc:
        sys.exit(f"【烧录后验证未完成】{exc}。请勿重烧密钥。关闭串口监视器后运行 verify.cmd。")


def check_identity(board):
    rows = [r for r in devices() if r["uid"] == board.uid or r["port"] == board.port]
    require(rows == [dict(port=board.port, uid=board.uid)], "设备变化或 USB 身份重复，已停止")


def choose_device(verify=False):
    if verify:
        print("仅重启并核对加密状态和固件版本，不写入 Flash 或 eFuse。")
    else:
        print("仅用于首次烧录新板。已加密仪表请双击 update-firmware.bat。")
    print("请关闭串口监视器，使用数据线连接仪表的原生 USB 口。")
    while True:
        rows = devices()
        if not rows:
            print("未检测到仪表。请检查数据线及 USB 端口。")
        for i, row in enumerate(rows, 1):
            print(f"  {i}. {row['port']}   USB 序列号 {row['uid']}")
        choice = input("输入 COM 端口或设备编号，R 重新检测，直接回车退出 > ").strip().lower()
        if choice in ("", "0", "q"):
            return None
        if choice == "r":
            continue
        selected = match_device(rows, choice)
        if selected:
            return selected
        print("端口或编号无效，请重新选择。")


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--port")
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--burn", action="store_true")
    mode.add_argument("--interactive", action="store_true")
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--verify", action="store_true")
    args=parser.parse_args()
    if args.verify:
        release = Release.load(IMAGE)
        selected = choose_device(verify=True)
        if selected:
            _, target = selected
            board = Board(**target)
            try:
                verify_board(board, release.manifest["build"])
            except Exception as exc:
                sys.exit(f"【验证未完成】{exc}。请勿重烧密钥。")
            finally:
                board.close()
        return
    key=FLASH.read_bytes()
    _, release=assemble(key)
    require(release==Release.load(IMAGE), "密钥、构建或发行包不匹配，请重新打包")
    print("固件校验通过，构建号", release.manifest["build"])
    print("本次将使用", IMAGE)
    if args.interactive:
        selected = choose_device()
        if selected is None:
            print("已退出，未写入设备。")
            return
    elif args.burn:
        require(bool(args.port), "必须指定 --port COM端口或设备编号")
        selected = match_device(devices(), args.port)
        require(selected is not None, "请核对原生 USB 串口或设备编号")
    else:
        print("离线检查通过，未连接设备")
        return
    number, target = selected
    board=Board(**target)
    try:
        provision(board,release,key,number)
    finally:
        board.close()


if __name__=="__main__":
    try:
        main()
    except FileNotFoundError as exc:
        sys.exit(f"缺少文件 {exc.filename}。请核对原密钥和构建文件，必要时双击 build.cmd。")
    except (ValueError, OSError, EOFError) as exc:
        sys.exit(f"未完成烧录：{exc}")
