#!/usr/bin/env python3
"""md-console's built-in tune: an original chiptune, written for md-console,
turned into YM2149 register frames for the firmware's very first start, before
any tune is on the card.

Eight bars in A minor at 125 beats a minute (a sixteenth note is 6 frames at
50 Hz), 768 frames, about 15 seconds, looping: a lead on channel A, a bass on
B, the chords as a fast arpeggio on C (the menu's sounds take C over for their
frames). Register 13 is never written (255), as in the card's tunes.

    python3 tools/make_tune.py                      # rp/src/include/console_tune_builtin.h
    python3 tools/make_tune.py --ymr build/tune.YMR # the same frames as a card tune

The header is committed; tests/host/test_make_tune.py checks it is what this
script writes. Standard library only.
"""
import argparse
import struct
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
HEADER = REPO / "rp/src/include/console_tune_builtin.h"
NAME = "Console theme"
AUTHOR = "md-console"

CLOCK = 2_000_000          # the ST's YM clock
FRAMES_PER_STEP = 6        # a sixteenth at 125 beats a minute, 50 frames a second
STEPS_PER_BAR = 16
REGS = 14
NO_WRITE = 255
MIXER = 0x38               # tones A, B and C on, noise off

NOTE_NAMES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6,
              "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}


def midi(name):
    """'A4' -> 69."""
    pitch, octave = name[:-1], int(name[-1])
    return 12 * (octave + 1) + NOTE_NAMES[pitch]


def period(note):
    hz = 440.0 * 2 ** ((note - 69) / 12)
    return min(4095, round(CLOCK / (16 * hz)))


# The lead: (note or None for a rest, length in sixteenths), 16 a bar.
LEAD = [
    [("A4", 4), ("C5", 2), ("E5", 2), ("D5", 2), ("C5", 2), ("B4", 2), ("C5", 2)],
    [("A4", 4), ("F4", 2), ("A4", 2), ("C5", 4), ("D5", 4)],
    [("E5", 4), ("G5", 2), ("E5", 2), ("D5", 2), ("C5", 2), ("D5", 2), ("E5", 2)],
    [("D5", 6), ("B4", 2), ("G4", 4), (None, 4)],
    [("A4", 4), ("C5", 2), ("E5", 2), ("A5", 4), ("G5", 2), ("E5", 2)],
    [("F5", 4), ("E5", 2), ("D5", 2), ("C5", 4), ("A4", 4)],
    [("B4", 4), ("D5", 2), ("G5", 2), ("F5", 2), ("E5", 2), ("D5", 2), ("B4", 2)],
    [("C5", 4), ("B4", 4), ("A4", 8)],
]
# The chords, two halves a bar: the bass's root and the arpeggio's notes.
CHORDS = [
    [("A2", ["A4", "C5", "E5"])] * 2,
    [("F2", ["F4", "A4", "C5"])] * 2,
    [("C3", ["E4", "G4", "C5"])] * 2,
    [("G2", ["D4", "G4", "B4"])] * 2,
    [("A2", ["A4", "C5", "E5"])] * 2,
    [("F2", ["F4", "A4", "C5"])] * 2,
    [("G2", ["D4", "G4", "B4"])] * 2,
    [("E2", ["E4", "G#4", "B4"]), ("A2", ["A4", "C5", "E5"])],
]


def lead_events():
    """(step, note, length) for every note of the lead."""
    out, step = [], 0
    for bar in LEAD:
        assert sum(n for _, n in bar) == STEPS_PER_BAR, bar
        for note, length in bar:
            if note:
                out.append((step, midi(note), length))
            step += length
    return out


def frames():
    steps = len(LEAD) * STEPS_PER_BAR
    total = steps * FRAMES_PER_STEP
    lead_at = {}
    for step, note, length in lead_events():
        for f in range(length * FRAMES_PER_STEP):
            lead_at[step * FRAMES_PER_STEP + f] = (note, f, length * FRAMES_PER_STEP)
    out = []
    for f in range(total):
        r = [0] * REGS
        step, within = divmod(f, FRAMES_PER_STEP)
        bar, in_bar = divmod(step, STEPS_PER_BAR)
        root, arp = CHORDS[bar][in_bar // (STEPS_PER_BAR // 2)]
        # A: the lead, a pluck that settles, and a frame of silence before
        # the next note so repeated notes are heard.
        lead = lead_at.get(f)
        vol_a = 0
        if lead:
            note, age, length = lead
            p = period(note)
            r[0], r[1] = p & 0xFF, p >> 8
            vol_a = 0 if age == length - 1 else max(10, 13 - age // 3)
        # B: the bass, eighths on the root and its octave, each decaying.
        eighth, age_b = divmod(f, 2 * FRAMES_PER_STEP)
        bass = midi(root) + (12 if eighth % 2 else 0)
        p = period(bass)
        r[2], r[3] = p & 0xFF, p >> 8
        vol_b = max(7, 13 - age_b)
        # C: the chord as an arpeggio, a note a frame, louder on each beat.
        p = period(midi(arp[f % len(arp)]))
        r[4], r[5] = p & 0xFF, p >> 8
        vol_c = 9 if (step % 4 == 0 and within < 3) else 7
        r[6] = 0
        r[7] = MIXER
        r[8], r[9], r[10] = vol_a, vol_b, vol_c
        r[11], r[12], r[13] = 0, 0, NO_WRITE
        out.append(bytes(r))
    return out


def header_text(fr):
    lines = [
        "/**",
        " * File: console_tune_builtin.h",
        " * Description: md-console's built-in tune, an original written for it:",
        " *              YM2149 registers, 14 a frame at 50 Hz, for the very first",
        " *              start, before any tune is on the card. Written by",
        " *              tools/make_tune.py: do not edit.",
        " */",
        "#ifndef CONSOLE_TUNE_BUILTIN_H",
        "#define CONSOLE_TUNE_BUILTIN_H",
        "",
        "#include <stdint.h>",
        "",
        f'#define CONSOLE_TUNE_BUILTIN_NAME "{NAME}"',
        f'#define CONSOLE_TUNE_BUILTIN_AUTHOR "{AUTHOR}"',
        f"#define CONSOLE_TUNE_BUILTIN_FRAMES {len(fr)}u",
        "",
        "static const uint8_t console_tune_builtin[] = {",
    ]
    for frame in fr:
        lines.append("    " + ", ".join(str(b) for b in frame) + ",")
    lines += ["};", "", "#endif /* CONSOLE_TUNE_BUILTIN_H */", ""]
    return "\n".join(lines)


def ymr_bytes(fr):
    """The frames as a card tune (tools/make_sample.py's MUSIC format)."""
    head = b"MDCY" + struct.pack("<HHII", 1, 50, len(fr), 0)
    head += NAME.encode().ljust(32, b"\0") + AUTHOR.encode().ljust(32, b"\0")
    return head + b"".join(fr)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--header", type=Path, default=HEADER, help="the C header to write")
    ap.add_argument("--ymr", type=Path, help="also write the frames as a card tune")
    args = ap.parse_args()
    fr = frames()
    args.header.write_text(header_text(fr))
    print(f"{args.header}: {len(fr)} frames, {len(fr) * REGS} bytes")
    if args.ymr:
        args.ymr.write_bytes(ymr_bytes(fr))
        print(f"{args.ymr}: a card tune")


if __name__ == "__main__":
    main()
