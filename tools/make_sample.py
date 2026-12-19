#!/usr/bin/env python3
"""make_sample.py: md-console's sample content, made from the crackers' collection.

Reads the collection's committed tables (colections-adaptation-multidevice: src/results/*.tsv,
src/catalogue/*.csv) and its screenshot store (the mirror's shots/), and a folder of .ym tunes,
and writes the card's `console` folder: the files md-console reads with fixed offsets and no
parsing. Nothing of the games is ever written inside the repository: the default output is
build/sample (gitignored). Standard library only.

    python3 tools/make_sample.py [--collection DIR] [--shots DIR] [--ym DIR]
                                 [--letters BT] [--out build/sample]

Layout of OUT/console (8.3 names, little-endian numbers, text in the font's ASCII 32..127):

  INDEX/<L>.IDX   one per letter, `0` for numbers and symbols, A..Z: a 16-byte header ("MDCI",
                  u16 version, u16 count, u16 record size, the letter, padding) then `count`
                  96-byte records, sorted as D-19 says (a leading "The", "A", "An" ignored):
                    0  u32 game id (crc32 of the folded title)
                    4  title[40]          44 publisher[24]      68 crackers' disk[20]
                   88  u16 year (0: unknown)  90 u8 disks in the set
                   91  u8 flags: 1 works on the ST, 2 works on the STE, 4 patched for the
                       Multi-device, 8 title picture, 16 play picture, 32 crackers' menu picture
                   92  u32 menu id (crc32 of the menu disk's name)
  GAME/<id>.PIC   the title screen, GAME/<id>.PLY a play screen, MENU/<menu id>.MNU the crackers'
                  menu: a 16-byte header ("MDCP", u16 version 2, u16 width 320, u16 height 200,
                  u8 colours used, u8 ground, u8 quiet, padding), 16 palette words (ST 0RGB, 3 bits a channel), then
                  320x200 at 4 bits a pixel, the left pixel in the high nibble (32,048 bytes in all).
                  Colours on the ST's 512, at most 16, white at index 15 (D-12). Ground is the
                  darkest entry of 1..14 (0 unless one is darker), quiet the entry of 0..14
                  closest to mid-brightness that is not the ground's colour (15 if none): the
                  menu's two colours over the picture, chosen here so the RP does not.
  GAME/<id>.TIL   the 64x40 tile: a 16-byte header ("MDCT", u16 version 2, u16 64, u16 40), 64x40
                  palette indices of the title picture's palette at 4 bits a pixel, then the
                  ghost: 64x40 bits, a row of 8 bytes, the left pixel in bit 7, set where the RP
                  draws the screen's quiet colour and clear for its ground. The ghost is the
                  tile's brightness (0..15, stretched to the tile's own range) through a 4x4
                  ordered dither: set when 29 g + 30 > 30 bayer[y % 4][x % 4].
  MUSIC/<n>.YMR   a tune: a 80-byte header ("MDCY", u16 version, u16 rate 50, u32 frames, u32 loop
                  frame, name[32], author[32]) then 14 YM registers a frame (register 13 = 255:
                  no write).

Only the letters given (--letters) get pictures and tiles; every letter gets its index.
"""

from __future__ import annotations

import argparse
import csv
import os
import re
import struct
import sys
import unicodedata
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
HOME = Path.home()
VERSION = 1
PIC_VERSION = 2  # the ground and quiet colours in the header
TIL_VERSION = 2  # the ghost as a dithered mask
BAYER = (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)
GROUPS = {"AUTOMATION": "Automation", "DBUG": "D-Bug", "MEDWAY": "Medway Boys",
          "POMPEY": "Pompey Pirates", "ADRENALIN": "Adrenalin", "CYNX": "Cynix",
          "KLAPAUZIUS": "Klapauzius", "SUPERIOR": "Superior", "FOF": "Flame of Finland"}
TUNES = ["Hippel.Jochen (Mad Max)/Rollout/Rollout2.ym",
         "Alderton.Nic (Count 0)/Awesome/Awesome5.ym",
         "Daglish.Ben/Terramex.ym",
         "Gaubatz.Gunnar (Big Alec)/Punish Your Machine/PYM Menu.ym",
         "Lary.Emmanuel (Lap)/Lap12.ym",
         "Follin.Bros/Bionic Commando/Bionic Commando 1.ym",
         "Seemann.Frank (Tao)/Stmygm 2/Walk_on_ice.ym"]


# ---- Text -------------------------------------------------------------------------------------

def ascii_text(s: str, n: int) -> bytes:
    """`s` in the font's characters (ASCII 32..127), accents dropped, cut to `n` bytes, padded."""
    t = unicodedata.normalize("NFKD", s or "").encode("ascii", "ignore").decode()
    t = "".join(c if 32 <= ord(c) < 127 else "?" for c in t)
    return t.encode()[:n].ljust(n, b"\0")


def sort_key(title: str) -> str:
    return re.sub(r"^(the|a|an)\s+", "", title.strip(), flags=re.I).upper()


def letter_of(title: str) -> str:
    c = sort_key(title)[:1]
    return c if "A" <= c <= "Z" else "0"


def crc_id(s: str) -> int:
    return zlib.crc32(s.lower().encode()) & 0xFFFFFFFF


def disk_name(group: str, disk: str) -> str:
    n = (re.search(r"\d+", disk.split("/")[-1]) or [""])[0].lstrip("0")
    return GROUPS.get(group, group.title()) + (f" {n}" if n else "")


# ---- Pictures ---------------------------------------------------------------------------------

def png_pixels(path: Path):
    """(width, height, pixel(x, y) -> (r, g, b)) of an 8-bit PNG: palette, RGB or RGBA."""
    d = path.read_bytes()
    assert d[:8] == b"\x89PNG\r\n\x1a\n", path
    i, idat, plte = 8, b"", None
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8]); body = d[i + 8:i + 8 + n]; i += 12 + n
        if t == b"IHDR":
            w, h, bd, ct, _, _, il = struct.unpack(">IIBBBBB", body)
        elif t == b"PLTE":
            plte = [tuple(body[k:k + 3]) for k in range(0, n, 3)]
        elif t == b"IDAT":
            idat += body
    if bd != 8 or il or ct not in (2, 3, 6):
        raise ValueError(f"{path}: only 8-bit, non-interlaced palette, RGB or RGBA PNGs")
    bpp = {2: 3, 3: 1, 6: 4}[ct]; stride = w * bpp
    raw = zlib.decompress(idat); out = bytearray(); prev = bytearray(stride); p = 0
    for _ in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + stride]); p += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += line; prev = line

    def px(x, y):
        k = (y * w + x) * bpp
        return plte[out[k]] if ct == 3 else tuple(out[k:k + 3])
    return w, h, px


def st_screen(path: Path):
    """A Hatari screenshot (the 416x276 screen with its border, or the 320x200 picture alone, at any
    whole scale) as the ST's
    320x200 picture: indices 0..15 and a palette of ST colours (r, g, b in 0..7), white at 15.
    Returns (indices, palette, colours seen before reduction)."""
    w, h, px = png_pixels(path)
    if w % 416 == 0 and h >= 229 * (w // 416):  # Hatari's border (any bottom depth): the picture at (48, 29)
        sx = sy = w // 416
        ox, oy = 48, 29
    elif w % 320 == 0 and h % 200 == 0:    # the picture alone
        sx, sy, ox, oy = w // 320, h // 200, 0, 0
    else:
        raise ValueError(f"{path}: {w}x{h} is neither a Hatari screen nor a 320x200 picture")
    st = lambda v: (v * 7 + 127) // 255
    pix = [tuple(st(v) for v in px((ox + x) * sx, (oy + y) * sy)) for y in range(200) for x in range(320)]
    count: dict = {}
    for c in pix:
        count[c] = count.get(c, 0) + 1
    white = (7, 7, 7)
    others = sorted((c for c in count if c != white), key=lambda c: -count[c])[:15]
    pal = others + [(0, 0, 0)] * (15 - len(others)) + [white]
    near: dict = {}

    def idx(c):
        if c not in near:
            near[c] = min(range(16), key=lambda k: sum((a - b) ** 2 for a, b in zip(pal[k], c)))
        return near[c]
    return [idx(c) for c in pix], pal, len(count)


def pack4(indices) -> bytes:
    return bytes((indices[k] << 4) | indices[k + 1] for k in range(0, len(indices), 2))


def palette_words(pal) -> bytes:
    return b"".join(struct.pack("<H", (r << 8) | (g << 4) | b) for r, g, b in pal)


def st_luma(c) -> int:
    """Brightness of an ST colour (3 bits a channel), 0..1000, in integers."""
    return (299 * c[0] + 587 * c[1] + 114 * c[2]) // 7


def palette_roles(pal) -> tuple[int, int]:
    """The menu's ground (the darkest of entries 1..14, else 0) and quiet colour (the entry of 0..14
    nearest mid-brightness, 110 of 255, whose colour is not the ground's; 15 if none)."""
    dark = 0
    for k in range(1, 15):
        if st_luma(pal[k]) < st_luma(pal[dark]):
            dark = k
    best, best_gap = 15, None
    for k in range(15):
        if tuple(pal[k]) == tuple(pal[dark]):
            continue
        gap = abs(st_luma(pal[k]) - 431)
        if best_gap is None or gap < best_gap:
            best, best_gap = k, gap
    return dark, best


def pic_bytes(indices, pal, colours: int) -> bytes:
    ground, quiet = palette_roles(pal)
    head = b"MDCP" + struct.pack("<HHHBBB", PIC_VERSION, 320, 200, min(colours, 255), ground,
                                 quiet) + b"\0" * 3
    return head + palette_words(pal) + pack4(indices)


def luma(c) -> float:
    return (0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]) * 255 / 7


def tile_bytes(indices, pal) -> bytes:
    """64x40: each 5x5 block's mean colour, then the nearest entry of the palette (the commonest
    colour turned dithered skies into noise); the ghost's brightness stretched to the tile's range."""
    tile = []
    for ty in range(40):
        for tx in range(64):
            m = [0, 0, 0]
            for y in range(5):
                for x in range(5):
                    c = pal[indices[(ty * 5 + y) * 320 + tx * 5 + x]]
                    m = [m[0] + c[0], m[1] + c[1], m[2] + c[2]]
            tile.append(min(range(16), key=lambda k: sum((pal[k][j] - m[j] / 25) ** 2 for j in range(3))))
    ls = [luma(pal[k]) for k in tile]
    lo, hi = min(ls), max(ls)
    ghost = [min(15, round(15 * ((v - lo) / max(1.0, hi - lo)) ** 0.6)) for v in ls]
    head = b"MDCT" + struct.pack("<HHH", TIL_VERSION, 64, 40) + b"\0" * 6
    return head + pack4(tile) + ghost_mask(ghost)


def ghost_mask(ghost) -> bytes:
    """The ghost's brightness through the 4x4 ordered dither, a bit a pixel, the left in bit 7."""
    out = bytearray(64 * 40 // 8)
    for y in range(40):
        for x in range(64):
            if 29 * ghost[y * 64 + x] + 30 > 30 * BAYER[(y & 3) * 4 + (x & 3)]:
                out[(y * 64 + x) // 8] |= 0x80 >> (x & 7)
    return bytes(out)


# ---- Tunes (.ym: LHA -lh5- around YM5!/YM6!, or the old YM2!/YM3! dumps) ----------------------

class Bits:
    def __init__(self, data: bytes):
        self.d, self.pos = data, 0

    def peek(self, n: int) -> int:
        v = 0
        for k in range(n):
            p = self.pos + k
            byte = self.d[p >> 3] if (p >> 3) < len(self.d) else 0
            v = (v << 1) | ((byte >> (7 - (p & 7))) & 1)
        return v

    def get(self, n: int) -> int:
        v = self.peek(n); self.pos += n; return v


def canonical(lengths):
    table, code = {}, 0
    for ln in range(1, 17):
        for sym, l in enumerate(lengths):
            if l == ln:
                table[(ln, code)] = sym; code += 1
        code <<= 1
    return table


def decode_sym(b: Bits, table, single):
    if single is not None:
        return single
    code = ln = 0
    while True:
        code = (code << 1) | b.get(1); ln += 1
        s = table.get((ln, code))
        if s is not None:
            return s
        if ln > 16:
            raise ValueError("bad Huffman code")


def read_pt_len(b: Bits, nn: int, nbit: int, special: int):
    n = b.get(nbit)
    if n == 0:
        return None, b.get(nbit)
    lens = [0] * nn; i = 0
    while i < n:
        c = b.peek(3); b.get(3)
        if c == 7:
            while b.get(1):
                c += 1
        lens[i] = c; i += 1
        if i == special:
            for _ in range(b.get(2)):
                lens[i] = 0; i += 1
    return canonical(lens), None


def lh5(data: bytes, size: int) -> bytes:
    """LHA's -lh5- (an 8 KB window, static Huffman blocks), as ar002 decodes it."""
    NC, NP, NT, CBIT, PBIT, TBIT = 510, 14, 19, 9, 4, 5
    b, out, block = Bits(data), bytearray(), 0
    while len(out) < size:
        if block == 0:
            block = b.get(16)
            pt, pt1 = read_pt_len(b, NT, TBIT, 3)
            n = b.get(CBIT)
            if n == 0:
                ct, ct1 = None, b.get(CBIT)
            else:
                lens = [0] * NC; i = 0
                while i < n:
                    c = decode_sym(b, pt, pt1)
                    if c <= 2:
                        for _ in range(1 if c == 0 else b.get(4) + 3 if c == 1 else b.get(CBIT) + 20):
                            lens[i] = 0; i += 1
                    else:
                        lens[i] = c - 2; i += 1
                ct, ct1 = canonical(lens), None
            pp, pp1 = read_pt_len(b, NP, PBIT, -1)
        block -= 1
        c = decode_sym(b, ct, ct1)
        if c < 256:
            out.append(c)
        else:
            j = decode_sym(b, pp, pp1)
            if j:
                j = (1 << (j - 1)) + b.get(j - 1)
            start = len(out) - j - 1
            for k in range(c - 253):
                out.append(out[start + k])
    return bytes(out[:size])


def ym_frames(data: bytes):
    """(name, author, frames of 14 registers, loop frame) of a .ym file's bytes."""
    if data[2:7] == b"-lh5-":
        packed, size = struct.unpack("<II", data[7:15])
        start = data[0] + 2
        data = lh5(data[start:start + packed], size)
    tag = data[:4]
    if tag in (b"YM2!", b"YM3!", b"YM3b"):
        body = data[4:-4] if tag == b"YM3b" else data[4:]
        loop = struct.unpack("<I", data[-4:])[0] if tag == b"YM3b" else 0
        n = len(body) // 14
        return "", "", [bytes(body[r * n + f] for r in range(14)) for f in range(n)], loop
    if tag not in (b"YM5!", b"YM6!"):
        raise ValueError(f"not a YM2/3/5/6 tune: {tag!r}")
    n, attrs, drums, _clock, _rate, loop = struct.unpack(">IIHIHI", data[12:32])
    p = 34 + struct.unpack(">H", data[32:34])[0]
    for _ in range(drums):
        p += 4 + struct.unpack(">I", data[p:p + 4])[0]
    strs = []
    for _ in range(3):
        e = data.index(b"\0", p); strs.append(data[p:e].decode("latin-1")); p = e + 1
    regs = data[p:p + 16 * n]
    if attrs & 1:  # interleaved: every frame of register 0, then register 1...
        frames = [bytes(regs[r * n + f] for r in range(14)) for f in range(n)]
    else:
        frames = [bytes(regs[f * 16:f * 16 + 14]) for f in range(n)]
    return strs[0], strs[1], frames, loop


def ymr_bytes(name: str, author: str, frames, loop: int) -> bytes:
    head = (b"MDCY" + struct.pack("<HHII", VERSION, 50, len(frames), loop)
            + ascii_text(name, 32) + ascii_text(author, 32))
    return head + b"".join(frames)


# ---- The catalogue ----------------------------------------------------------------------------

def table(path: Path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t" if path.suffix == ".tsv" else ","))


def publishers(collection: Path) -> dict:
    """The collection's own lookup (games_json.publishers: Atarimania, then TOSEC), by folded title."""
    for sub in ("tools/catalogue", "tools/dev"):
        sys.path.insert(0, str(collection / sub))
    import games_json  # noqa: E402  (the collection's committed code)
    return games_json.publishers(), games_json.fold


def games(collection: Path):
    """Every game that works on the STE (works or patched-works), once per title, with its facts."""
    res = table(collection / "src/results/results.tsv")
    excluded = {(r["disk"], r["title"]) for r in table(collection / "src/results/excluded.tsv")}
    sets = {(r["disk"], r["title"]): r for r in table(collection / "src/catalogue/catalogue.csv")}
    years = {r["title"].lower(): r["year"] for r in table(collection / "src/catalogue/years.csv")}
    menus = {r["disk"]: r["shot"] for r in table(collection / "src/results/menus.tsv")}
    st = {(r["title"], r["disk"]): r["verdict"] for r in res if r["machine"] == "st-104"}
    pubs, fold = publishers(collection)
    seen, out = set(), []
    for r in res:
        t = r["title"]
        if (r["machine"] != "ste-162" or r["verdict"] not in ("works", "patched-works")
                or t.lower().endswith(" data") or t.lower() in seen or (r["disk"], t) in excluded):
            continue
        seen.add(t.lower())
        c = sets.get((r["disk"], t), {})
        y = years.get(t.lower(), "")
        flags = 2 | (1 if "works" in st.get((t, r["disk"]), "") else 0) | (4 if r["verdict"] == "patched-works" else 0)
        out.append({"title": t, "group": r["group"], "disk": r["disk"], "year": int(y) if y.isdigit() else 0,
                    "publisher": pubs.get(fold(t), ""), "disks": max(1, int(c.get("set_size") or 1)),
                    "flags": flags, "title_shot": r["thumbnail"] or r["evidence"], "play_shot": r["evidence"],
                    "menu_shot": menus.get(r["disk"], ""), "menu_id": crc_id(r["disk"]), "id": crc_id(t)})
    ids = {}
    for g in out:
        if g["id"] in ids:
            raise SystemExit(f"two titles share id {g['id']:08x}: {ids[g['id']]!r}, {g['title']!r}")
        ids[g["id"]] = g["title"]
    return sorted(out, key=lambda g: sort_key(g["title"]))


def idx_bytes(letter: str, entries) -> bytes:
    head = b"MDCI" + struct.pack("<HHH", VERSION, len(entries), 96) + letter.encode() + b"\0" * 5
    recs = b"".join(struct.pack("<I", g["id"]) + ascii_text(g["title"], 40) + ascii_text(g["publisher"], 24)
                    + ascii_text(disk_name(g["group"], g["disk"]), 20)
                    + struct.pack("<HBBI", g["year"], g["disks"], g["flags"], g["menu_id"]) for g in entries)
    return head + recs


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--collection", type=Path, default=HOME / "mister_wkspc" / "colections-adaptation-multidevice")
    ap.add_argument("--shots", type=Path, default=Path("/Volumes/MacData/floppydb-mirror/shots"),
                    help="the collection's screenshot store (its MIRROR/shots)")
    ap.add_argument("--ym", type=Path, default=HOME / "mister_wkspc" / "YM")
    ap.add_argument("--letters", default="BT", help="the letters whose games get pictures")
    ap.add_argument("--out", type=Path, default=REPO / "build" / "sample")
    args = ap.parse_args()

    con = args.out / "console"
    for sub in ("INDEX", "GAME", "MENU", "MUSIC"):
        (con / sub).mkdir(parents=True, exist_ok=True)

    def shot(p: str):
        m = re.match(r"tools/dev/logs/([^/]+)/shots/(.+)", p or "")
        q = m and args.shots / m.group(1) / "shots" / m.group(2)
        return q if q and q.is_file() else None

    every = games(args.collection)
    by_letter: dict = {}
    for g in every:
        by_letter.setdefault(letter_of(g["title"]), []).append(g)
    over, skipped, menus_done, pictures = [], [], set(), 0

    def screen(path):
        try:
            return st_screen(path)
        except ValueError as err:
            skipped.append(str(err))
            return None
    for g in every:
        if letter_of(g["title"]) not in args.letters.upper():
            continue
        title = shot(g["title_shot"])
        conv = screen(title) if title else None
        if conv:
            ind, pal, n = conv
            (con / "GAME" / f"{g['id']:08X}.PIC").write_bytes(pic_bytes(ind, pal, n))
            (con / "GAME" / f"{g['id']:08X}.TIL").write_bytes(tile_bytes(ind, pal))
            g["flags"] |= 8; pictures += 1
            if n > 16:
                over.append((g["title"], "title", n))
        play = shot(g["play_shot"])
        conv = screen(play) if play and play != title else None
        if conv:
            ind, pal, n = conv
            (con / "GAME" / f"{g['id']:08X}.PLY").write_bytes(pic_bytes(ind, pal, n))
            g["flags"] |= 16; pictures += 1
            if n > 16:
                over.append((g["title"], "play", n))
        menu = shot(g["menu_shot"])
        if menu and g["menu_id"] not in menus_done:
            conv = screen(menu)
            if conv:
                ind, pal, n = conv
                (con / "MENU" / f"{g['menu_id']:08X}.MNU").write_bytes(pic_bytes(ind, pal, n))
                menus_done.add(g["menu_id"]); pictures += 1
                if n > 16:
                    over.append((g["disk"], "menu", n))
        if g["menu_id"] in menus_done:
            g["flags"] |= 32
    for letter in ["0"] + [chr(c) for c in range(ord("A"), ord("Z") + 1)]:
        (con / "INDEX" / f"{letter}.IDX").write_bytes(idx_bytes(letter, by_letter.get(letter, [])))
    for n, rel in enumerate(TUNES, 1):
        name, author, frames, loop = ym_frames((args.ym / rel).read_bytes())
        (con / "MUSIC" / f"{n:02d}.YMR").write_bytes(ymr_bytes(name, author, frames, loop))
    with open(args.out / "over16.txt", "w") as f:
        for what, kind, n in over:
            f.write(f"{n}\t{kind}\t{what}\n")
    (args.out / "skipped.txt").write_text("".join(s + "\n" for s in skipped))
    print(f"{len(every)} games in {len(by_letter)} letters; {pictures} pictures for {args.letters}; "
          f"{len(over)} had more than 16 colours (over16.txt), {len(skipped)} skipped (skipped.txt); "
          f"{len(TUNES)} tunes -> {con}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
