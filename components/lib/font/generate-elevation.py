"""Regenerate the tall altitude digits with fontTools and lv_font_conv."""
from pathlib import Path
import shutil
import subprocess
from fontTools.ttLib import TTFont


def main():
    root = Path(__file__).resolve().parents[3]
    source = root / "managed_components/lvgl__lvgl/scripts/built_in_font/Montserrat-Medium.ttf"
    font = TTFont(source)
    # Preserve the full height while fitting four digits beside the title and unit.
    for char in "-0123456789":
        name = font.getBestCmap()[ord(char)]
        glyph = font["glyf"][name]
        assert not glyph.isComposite()
        glyph.coordinates.scale((0.59, 1))
        width, bearing = font["hmtx"][name]
        font["hmtx"][name] = round(width * 0.59), round(bearing * 0.59)
    for table in ("fpgm", "prep", "cvt "):
        if table in font:
            del font[table]
    font["glyf"].removeHinting()
    target = Path("build/elevation.ttf")
    (root / target).parent.mkdir(exist_ok=True)
    font.save(root / target)
    subprocess.run([
        shutil.which("npx") or "npx", "--yes", "lv_font_conv",
        "--size", "202", "--bpp", "4", "--format", "lvgl", "--lv-include", "lvgl.h",
        "--font", target.as_posix(), "-r", "0x2D,0x30-0x39", "--no-compress",
        "--no-prefilter", "--lv-font-name", "elevation_digits",
        "-o", "components/lib/font/elevation-digits.c",
    ], cwd=root, check=True)


if __name__ == "__main__":
    main()
