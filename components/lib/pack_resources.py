"""Build instrument raw resources and matching firmware checksums."""
from itertools import groupby
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parent
FRAME = 480 * 480 * 2


def pack(dash):
    # Seven RGB565 backgrounds, then the original glyphs, points, captions and gear tiles.
    tail = dash[7 * FRAME:]
    table = 11 * 96 * 160 + 13 * 30 * 48
    length = struct.unpack_from("<I", tail, table + 1080 * 4)[0]
    if table + 1081 * 4 + ((length + 3) & ~3) + 7 * 152 * 64 * 2 + 12 * 152 * 96 * 2 != len(tail):
        raise ValueError("unexpected dashboard layout")
    data = bytearray()
    offsets = [0]
    for i in range(7):
        pixels = struct.iter_unpack("<H", dash[i * FRAME:(i + 1) * FRAME])
        for (color,), run in groupby(pixels):
            count = sum(1 for _ in run)
            while count:
                n = min(count, 65535)
                data.extend(struct.pack("<HH", n, color))
                count -= n
        offsets.append(len(data))
    return data + tail, offsets


def main(out):
    fs = out / "fs"
    fs.mkdir(parents=True, exist_ok=True)
    dash, offsets = pack((ROOT / "speed/dash.bin").read_bytes())
    voice = (ROOT / "audio/voices.bin").read_bytes()
    (out / "assets.bin").write_bytes(dash + voice)
    header = "#define BG_OFFSETS {" + ",".join(map(str, offsets)) + "}\n"
    for name, filename, data in [("DASH", "dash.rle", dash), ("VOICE", "voices.bin", voice)]:
        (fs / filename).write_bytes(data)
        header += f"#define {name}_SIZE {len(data)}u\n#define {name}_CRC 0x{zlib.crc32(data):08x}u\n"
    (out / "resource_sizes.h").write_text(header, encoding="ascii")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
