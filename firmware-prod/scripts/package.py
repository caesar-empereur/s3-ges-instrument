"""Build a raw, host-encrypted full flash image."""
import hashlib
import io
import json
import struct
import sys
from bundle import bundle
import espsecure
import esptool
from keys import ROOT, UPDATER, FLASH, FINGERPRINT

sys.path.insert(0, str(UPDATER))
from firmware import PLAIN_NAME, ENC_NAME, SIZE, META, MAGIC, CHECK, Release, require, digest

BUILD = ROOT.parent / "build" / "prod"
OUT = ROOT / "customer/updater"
PLAIN = ROOT / "private" / PLAIN_NAME
IMAGE = OUT / ENC_NAME
FILES = {0: "bootloader/bootloader.bin", 0x10000: "partition_table/partition-table.bin",
         0x20000: "s3-ges-instrument.bin", 0xba0000: "esp-idf/lib/instrument/assets.bin"}


def parts():
    require(esptool.__version__ == "4.12.0", "需要 esptool 4.12.0")
    cfg = json.loads((BUILD / "config/sdkconfig.json").read_text())
    for opt in ("SECURE_FLASH_ENC_ENABLED", "SECURE_FLASH_ENCRYPTION_MODE_RELEASE",
                "SECURE_FLASH_ENCRYPTION_AES128", "SECURE_ENABLE_SECURE_ROM_DL_MODE",
                "ESPTOOLPY_FLASHSIZE_16MB",
                "IDF_TARGET_ESP32S3"):
        require(cfg.get(opt) is True, "量产配置不符 " + opt)
    require(not cfg.get("NVS_ENCRYPTION"), "必须关闭 NVS 加密")
    require(not cfg.get("SECURE_BOOT"), "当前流程未配置 Secure Boot")
    args = json.loads((BUILD / "flasher_args.json").read_text())
    require({int(k,0):v for k,v in args["flash_files"].items()} == FILES, "烧录地址不匹配")
    blobs = {a:(BUILD / name).read_bytes() for a,name in FILES.items()}
    table = blobs[0x10000]
    rows = [(1,2,0x11000,0x5000,b"nvs",0), (0,0,0x20000,0xb80000,b"factory",0),
            (1,0x40,0xba0000,0x460000,b"assets",0)]
    head = b"".join(struct.pack("<HBBII16sI",0x50aa,*r) for r in rows)
    expected = head + b"\xeb\xeb" + b"\xff"*14 + hashlib.md5(head).digest()
    require(table == expected.ljust(3072,b"\xff"), "分区表错误，请重新构建")
    for addr, limit in [(0,65536), (0x20000,0xb80000)]:
        b = blobs[addr]
        require(0 < len(b) <= limit and b[0] == 233 and b[12:14] == b"\x09\x00"
                and hashlib.sha256(b[:-32]).digest() == b[-32:], "镜像头、大小或摘要不符")
    app = blobs[0x20000]
    require(app[80:112].rstrip(b"\0") == b"s3-ges-instrument", "项目不匹配")
    elf = BUILD / "s3-ges-instrument.elf"
    require(app[176:208] == hashlib.sha256(elf.read_bytes()).digest(), "应用与 ELF 不匹配")
    require(elf.stat().st_mtime_ns >= (BUILD / "config/sdkconfig.h").stat().st_mtime_ns,
            "配置已变更，请完成量产构建后再打包")
    pack = BUILD / "esp-idf/lib/instrument/fs"
    assets = (pack/"dash.rle").read_bytes() + (pack/"voices.bin").read_bytes()
    require(0 < len(assets) <= 0x460000 and assets == blobs[0xba0000], "资源文件不匹配")
    require(elf.stat().st_mtime_ns >= (pack.parent / "resource_sizes.h").stat().st_mtime_ns,
            "资源已变更，请先完成量产构建")
    return blobs


def xts(data, addr, key, decrypt=False):
    out = io.BytesIO()
    espsecure._flash_encryption_operation_aes_xts(out, io.BytesIO(data), addr,
                                                 io.BytesIO(key), decrypt)
    return out.getvalue()


def assemble(key):
    require(len(key) == 32 and key[:16] != key[16:], "Flash 密钥无效")
    require(hashlib.sha256(key).hexdigest() == FINGERPRINT.read_text().strip(),
            "Flash 密钥与本批次不符")
    plain = bytearray(b"\xff"*SIZE)
    image = plain.copy()
    blobs = parts()
    for addr, data in blobs.items():
        end = addr + len(data)
        plain[addr:end] = data
        if addr == 0xba0000:
            image[addr:end] = data
            continue
        image[addr:end] = xts(data, addr, key)
        require(xts(image[addr:end], addr, key, True) == data, "加密回读校验失败")
    image[META:CHECK] = MAGIC + blobs[0x20000][176:192]
    image[CHECK:CHECK+32] = digest(image)
    return plain, Release.verify(bytes(image))


def publish():
    plain, release = assemble(FLASH.read_bytes())
    OUT.mkdir(parents=True, exist_ok=True)
    PLAIN.parent.mkdir(exist_ok=True, parents=True)
    for path, data in [(PLAIN,plain), (IMAGE,release.image)]:
        temp = path.with_suffix(".tmp")
        temp.write_bytes(data)
        temp.replace(path)
    bundle(IMAGE)
    from release_archive import register
    register(IMAGE)
    print(PLAIN, IMAGE, release.manifest, sep="\n")


if __name__ == "__main__":
    publish()
