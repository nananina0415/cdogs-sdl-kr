from pathlib import Path
import re
import struct
import sys


def read_font(path):
    for block in re.split(r"^STARTCHAR ", path.read_text(encoding="utf-8"), flags=re.M)[1:]:
        header, bitmap = re.split(r"\nBITMAP[ \t]*\n", block, maxsplit=1)
        metrics = {line.split()[0]: line.split()[1:] for line in header.splitlines() if line.strip()}
        code = int(metrics["ENCODING"][0])
        width, height, x, y = map(int, metrics["BBX"])
        advance = int(metrics["DWIDTH"][0])
        if not (0x20 <= code <= 0x52F or 0x1100 <= code <= 0x11FF or
                0x2000 <= code <= 0x26FF or 0x3130 <= code <= 0x318F or
                0xAC00 <= code <= 0xD7A3 or code == 0xFFFD):
            continue
        if advance not in (8, 16) or width not in (8, 16) or height != 16 or x != 0 or y != -2:
            continue
        rows = [int(row, 16) << (16 - width) for row in bitmap.splitlines()[:height]]
        yield code, advance // 8, rows


def main():
    source, output = map(Path, sys.argv[1:])
    glyphs = sorted(read_font(source))
    with output.open("wb") as file:
        file.write(b"UF16")
        file.write(struct.pack(">I", len(glyphs)))
        for code, width, rows in glyphs:
            file.write(struct.pack(">HB16H", code, width, *rows))


if __name__ == "__main__":
    main()
