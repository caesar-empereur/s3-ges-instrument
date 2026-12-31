"""Run after idf.py build. Verify every packed byte against the host assets."""
from pathlib import Path
import sys
import re
import struct
import zlib

root = Path(__file__).resolve().parents[1]
src = root / "components/lib"
pack = root / (sys.argv[1] if len(sys.argv)>1 else "build") / "esp-idf/lib/instrument"
meta = (pack / "resource_sizes.h").read_text()
dash = (pack / "fs/dash.rle").read_bytes()
voices = (pack / "fs/voices.bin").read_bytes()
for name, data in [("DASH", dash), ("VOICE", voices)]:
    assert f"#define {name}_SIZE {len(data)}u" in meta
    assert f"#define {name}_CRC 0x{zlib.crc32(data):08x}u" in meta
assert voices == (src / "audio/voices.bin").read_bytes()
offsets = list(map(int, re.search(r"BG_OFFSETS [{](.*)[}]", meta)[1].split(",")))
assert len(offsets) == 6 and offsets[0] == 0
raw = (src / "speed/dash.bin").read_bytes()
frame = 480 * 480 * 2
for i, (start, end) in enumerate(zip(offsets, offsets[1:])):
    pixels = bytearray()
    for count, color in struct.iter_unpack("<H2s", dash[start:end]):
        assert 0 < count <= (frame - len(pixels)) // 2
        pixels.extend(color * count)
    assert pixels == raw[i * frame:(i + 1) * frame]
assert dash[offsets[-1]:] == raw[5 * frame:]
assert (pack / "assets.bin").read_bytes() == dash + voices
assert len(dash) + len(voices) <= 0x460000
print("5 backgrounds, atlas, captions and voices match:", len(dash), len(voices))
