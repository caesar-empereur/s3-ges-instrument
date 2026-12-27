"""Only ESP32-S3 native USB devices. No serial ports are opened by enumeration."""
import re
import time
import zlib

import esptool
import serial
from serial.tools.list_ports import comports

from firmware import SIZE, require


SECTOR = 4096
EMPTY = b"\xff" * SECTOR


def regions(image):
    """Every sector belongs to exactly one run, including erased areas."""
    require(len(image) == SIZE, "镜像长度不符")
    start = 0
    blank = image[:SECTOR] == EMPTY
    for offset in range(SECTOR, SIZE, SECTOR):
        current = image[offset:offset+SECTOR] == EMPTY
        if current != blank:
            yield start, offset, blank
            start, blank = offset, current
    yield start, SIZE, blank


def devices():
    result=[]
    for p in comports():
        if (p.vid,p.pid)!=(0x303a,0x1001):
            continue
        uid=(p.serial_number or '').replace(':','').lower()
        if re.fullmatch('[0-9a-f]{12}',uid):
            result.append(dict(port=p.device,uid=uid))
    return sorted(result,key=lambda d:d['port'])


class Board:
    def __init__(self, uid, port):
        self.uid,self.port,self.esp=uid,port,None

    def connect(self, factory=False):
        require(esptool.__version__=="4.12.0", "需要 esptool 4.12.0")
        require(dict(uid=self.uid,port=self.port) in devices(),"请核对原设备和端口")
        chip=self.esp=esptool.detect_chip(port=self.port,connect_attempts=3)
        require(chip.CHIP_NAME=="ESP32-S3" and not chip.IS_STUB,"需要 ESP32-S3 ROM 下载模式")
        info=chip.get_security_info()
        require(not info["parsed_flags"]["SECURE_BOOT_EN"],"当前流程不支持 Secure Boot")
        if factory:
            require(not chip.secure_download_mode and info["flash_crypt_cnt"]==0,
                    "仅允许未加密的新板")
            require(bytes(chip.read_mac()).hex()==self.uid,"USB 身份与芯片不一致")
        else:
            require(chip.secure_download_mode and info["flash_crypt_cnt"]==7
                    and info["key_purposes"][0]==4,"仅支持本批已初始化的加密仪表")
        chip.flash_spi_attach(0)
        if factory:
            require((chip.flash_id()>>16)&255==0x18,"需要 16 MiB Flash")
        chip.flash_set_parameters(SIZE)

    def close(self):
        if self.esp is not None:
            chip,self.esp=self.esp,None
            try:
                chip.hard_reset()
            finally:
                chip._port.close()

    def find(self):
        for _ in range(30):
            for d in devices():
                if d['uid']==self.uid:
                    return d['port']
            time.sleep(.25)
        raise ValueError("USB 未重新出现，请接回原设备后重试")

    def write(self, data, progress, *, factory=False):
        runs = list(regions(data))
        chip = self.esp
        require(not chip.IS_STUB and chip.secure_download_mode != factory,
                "下载模式与烧录方式不匹配")
        if factory:
            # Only blank, preflighted boards can run the RAM stub.
            chip = self.esp = chip.run_stub()
            chip.flash_set_parameters(SIZE)
        step = chip.FLASH_WRITE_SIZE
        # Write bootloader last. ROM erases on FLASH_BEGIN, stub erases during
        # writes. Send no data for FF runs, but erase them even on a used board.
        plan = []
        for start, end, blank in runs:
            if not blank:
                raw = data[start:end]
                payload = zlib.compress(raw, 9) if factory else raw
                plan.append((start, end-start, payload))
        plan.sort(key=lambda item: item[0] == 0)
        total = sum(len(payload) for _, _, payload in plan)
        require(total > 0 and (factory or SECTOR % step == 0), "烧录参数异常")
        started = time.monotonic()
        print(f"整片 16 MiB，实际传输 {total/2**20:.2f} MiB。正在擦除空白区，请保持连接。")
        for start, end, blank in runs:
            if blank:
                if factory:
                    chip.erase_region(start, end-start)
                else:
                    # Same erase-only operation as esptool 4.12 erase_region in SDM.
                    chip.flash_begin(end-start, start, logging=False)
        sent = 0
        for start, length, payload in plan:
            if factory:
                chip.flash_defl_begin(length, len(payload), start)
            else:
                chip.flash_begin(length, start, logging=False)
            # esptool changes and restores mismatched timeouts per packet.
            # On Windows each change reconfigures the USB serial driver.
            previous = chip._port.timeout
            timeout = 30 if factory else 20
            chip._port.timeout = timeout
            try:
                send = chip.flash_defl_block if factory else chip.flash_block
                for seq, pos in enumerate(range(0, len(payload), step)):
                    block = payload[pos:pos+step]
                    send(block, seq, timeout=timeout)
                    sent += len(block)
                    if seq % 16 == 0 or sent == total:
                        progress(sent / total)
                if factory:
                    chip.flash_defl_finish(reboot=False, timeout=timeout)
            finally:
                if chip._port.is_open:
                    chip._port.timeout = previous
        print(f"\n擦除和传输共用时 {time.monotonic()-started:.1f} 秒。")

    def boot(self,build):
        self.close()
        time.sleep(.7)
        with serial.Serial(None,115200,timeout=.45) as link:
            link.dtr=link.rts=False
            link.port=self.find()
            link.open()
            end=time.monotonic()+45
            buf=b''
            while time.monotonic()<end:
                buf=(buf+link.read(1024))[-8192:]
                match=re.search(rb'S3GES_READY ([a-f0-9]+) (ASSETS|ERROR)',buf)
                if not match:
                    continue
                ident,source=(x.decode() for x in match.groups())
                require(len(ident)>=8 and build.startswith(ident),"启动版本与目标不符，已停止")
                require(source=="ASSETS",
                        "资源未成功加载，请重新连接修复")
                return
        raise ValueError("未收到新固件的启动确认，请检查屏幕和 USB 后重试")
