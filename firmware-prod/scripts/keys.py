"""Generate the production key once, inside the protected keys folder."""
import os
import hashlib
from pathlib import Path
from secrets import token_bytes
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
UPDATER = ROOT / "updater"
FINGERPRINT = ROOT / "config/flash.sha256"
KEYS = ROOT / "keys"
FLASH = KEYS / "flash.key"

if __name__ == "__main__":
    if FINGERPRINT.exists() or KEYS.exists():
        sys.exit("已有密钥目录或密钥指纹，禁止覆盖。请使用原密钥。")
    KEYS.mkdir(mode=0o700)
    if os.name == "nt":
        sid = subprocess.check_output(["whoami", "/user", "/fo", "csv", "/nh"]).split(b'"')[-2]
        subprocess.run(["icacls", str(KEYS), "/inheritance:r", "/grant:r",
                        "*" + sid.decode() + ":(OI)(CI)F"], check=True)
    with FLASH.open("xb") as f:
        f.write(token_bytes(32))
    FINGERPRINT.write_text(hashlib.sha256(FLASH.read_bytes()).hexdigest()+"\n")
    print("请离线备份密钥文件，切勿发给客户", FLASH)
