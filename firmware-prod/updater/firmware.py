"""Single 16 MiB flash image. No private material in the updater."""
from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
# Source checkout uses the customer folder. Extracted updater uses its own folder.
RELEASE = HERE.parent / "customer/updater" if (HERE / ".local-build").is_file() else HERE
MODEL = "esp32s3-21-amoled-ges"
PLAIN_NAME = MODEL + "-plain.bin"
ENC_NAME = MODEL + "-enc.bin"
FILES = (ENC_NAME,)
SIZE = 16 << 20
META = 0x17000  # unallocated sector after NVS
MAGIC = b"S3GES-XTS-V2"
CHECK = META + len(MAGIC) + 16


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(image):
    return sha256(image[:CHECK] + image[CHECK + 32:]).digest()


@dataclass(frozen=True)
class Release:
    image: bytes
    manifest: dict

    @classmethod
    def load(cls, path=RELEASE / FILES[0]):
        return cls.verify(path.read_bytes())

    @classmethod
    def verify(cls, data):
        require(len(data) == SIZE and data[META:CHECK-16] == MAGIC, "需要本仪表的整片加密镜像")
        require(data[CHECK:CHECK+32] == digest(data), "固件校验失败，请重新获取原始文件")
        info = dict(size=SIZE, sha256=sha256(data).hexdigest())
        return cls(data, dict(build=data[CHECK-16:CHECK].hex(), files={FILES[0]: info}))
