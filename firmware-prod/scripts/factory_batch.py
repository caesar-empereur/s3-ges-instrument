"""Interactive first provisioning. A separate process owns each serial connection."""
import argparse
import hashlib
from concurrent.futures import ProcessPoolExecutor, as_completed
from contextlib import redirect_stderr, redirect_stdout
from datetime import datetime
from pathlib import Path
import sys

from factory import (Board, FLASH, IMAGE, Release, assemble, check_identity, devices,
                     match_device, provision, require)

LIMIT = 10


def select(rows, choice):
    require(rows, "未找到设备")
    require(len({r["uid"] for r in rows}) == len({r["port"] for r in rows}) == len(rows),
            "端口或 USB 序列号重复，禁止批量写入")
    if choice == "BURN ALL":
        return list(enumerate(rows, 1))
    require(choice.startswith("BURN "), "请输入 BURN ALL 或 BURN 1,3,COM48")
    targets = []
    for token in choice[5:].split(","):
        item = match_device(rows, token)
        require(item and item not in targets, "无效或重复的设备：" + token)
        targets.append(item)
    return targets


def worker(number, row, manifest, folder, fingerprint):
    board = Board(**row)
    label = f"{board.port} {board.uid}"
    stage = "预检"
    console = sys.stdout

    def report(msg):
        nonlocal stage
        stage = msg
        print(f"[{label}] {msg}", file=console, flush=True)

    path = folder / f"{board.port}-{board.uid}.log"
    with path.open("x", encoding="utf-8", buffering=1) as log, redirect_stdout(log), redirect_stderr(log):
        try:
            report(stage)
            release = Release.load(IMAGE)
            require(release.manifest == manifest, "发布文件已变化")
            key = FLASH.read_bytes()
            require(hashlib.sha256(key).digest() == fingerprint, "密钥已变化")
            check_identity(board)
            try:
                provision(board, release, key, number, batch_confirmed=True, report=report)
            finally:
                board.close()
        except (Exception, SystemExit) as exc:
            print(f"Stopped at {stage}: {exc}")
            return f"未通过 [{stage}] {exc}"
    return "PASS"


def run(targets, manifest, folder, fingerprint, task=worker):
    failures = 0
    with (folder / "summary.txt").open("x", encoding="utf-8", buffering=1) as log:
        print(datetime.now().isoformat(), manifest["build"], file=log)
        for offset in range(0, len(targets), LIMIT):
            group = targets[offset:offset+LIMIT]
            with ProcessPoolExecutor(max_workers=len(group)) as pool:
                pending = {pool.submit(task, i, row, manifest, folder, fingerprint): row for i, row in group}
                for future in as_completed(pending):
                    row = pending[future]
                    try:
                        result = future.result()
                    except Exception as exc:
                        result = f"进程异常，需核验 {exc}"
                    failures += result != "PASS"
                    line = f"{row['port']} {row['uid']} {result}"
                    print(line, flush=True)
                    print(line, file=log)
    print(f"成功 {len(targets)-failures} 台，未通过 {failures} 台。记录保存在 {folder}")
    if failures:
        print("若 eFuse 已开始写入或状态不明，请先运行 verify.cmd，勿重复烧录密钥。")
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    key = FLASH.read_bytes()
    _, release = assemble(key)
    require(release == Release.load(IMAGE), "固件与构建不匹配，请执行 build.cmd")
    print("固件和密钥校验通过", release.manifest["build"])
    if args.check:
        return 0
    while True:
        rows = devices()
        print(f"发现 {len(rows)} 个候选端口，每组最多 {LIMIT} 台。仅接入同批次待生产的新板。")
        for i, row in enumerate(rows, 1):
            print(f"{i:2}. {row['port']} USB {row['uid']}")
        print("确认后逐台预检。通过的板子将清空 Flash、永久烧入共享密钥、关闭 JTAG 并启用安全下载。")
        print("请确认密钥已备份，使用独立供电的 HUB。开始后勿拔线或关闭窗口。")
        choice = input("全部输入 BURN ALL，指定设备输入 BURN 1,3,COM48，R 刷新，回车取消 > ").strip()
        if not choice:
            return 0
        if choice.upper() == "R":
            continue
        try:
            targets = select(rows, choice)
        except ValueError as exc:
            print(exc)
            continue
        folder = Path(__file__).resolve().parents[1] / "private" / "batches" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
        folder.mkdir(parents=True)
        return run(targets, release.manifest, folder, hashlib.sha256(key).digest())


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        sys.exit(f"批量生产未完成：{exc}")
