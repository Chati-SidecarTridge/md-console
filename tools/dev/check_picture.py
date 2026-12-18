#!/usr/bin/env python3
"""check_picture.py: does a screenshot show a sample picture as its file says, pixel for pixel?

    python3 tools/dev/check_picture.py SHOT.png PICTURE.PIC [--pic-row R] [--screen-rows A:B]

SHOT.png is a screenshot of the ST's 320x200 picture at any whole scale (tools/dev/hatari_run.py
takes them without borders); PICTURE.PIC is a picture in tools/make_sample.py's format. Screen rows
A..B-1 (default 0:78) are compared with the picture's rows from R (default 30: the menu's hero shows
the picture's rows 30..149 on screen rows 0..119), each pixel's colour reduced to the ST's 3 bits a
channel. Prints the mismatches and exits 1 if there are any. Standard library only.
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from make_sample import png_pixels  # noqa: E402  (tools/make_sample.py)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("shot", type=Path)
    ap.add_argument("pic", type=Path)
    ap.add_argument("--pic-row", type=int, default=30)
    ap.add_argument("--screen-rows", default="0:78")
    args = ap.parse_args()
    a, b = (int(v) for v in args.screen_rows.split(":"))
    w, h, px = png_pixels(args.shot)
    if w % 320 or h % 200:
        sys.exit(f"{args.shot}: {w}x{h} is not the 320x200 picture at a whole scale")
    s = w // 320
    d = args.pic.read_bytes()
    if d[:4] != b"MDCP":
        sys.exit(f"{args.pic}: not a picture")
    words = struct.unpack("<16H", d[16:48])
    pal = [((wd >> 8) & 7, (wd >> 4) & 7, wd & 7) for wd in words]
    bad = []
    for y in range(a, b):
        for x in range(320):
            k = (args.pic_row + y - a) * 320 + x
            byte = d[48 + k // 2]
            want = pal[byte >> 4 if k % 2 == 0 else byte & 15]
            got = tuple((v * 7 + 127) // 255 for v in px(x * s, y * s))
            if got != want:
                bad.append((x, y, got, want))
    total = (b - a) * 320
    print(f"{total - len(bad)} of {total} pixels as the picture's file says")
    for x, y, got, want in bad[:10]:
        print(f"  ({x},{y}): {got}, the file says {want}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
