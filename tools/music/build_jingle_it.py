#!/usr/bin/env python3
"""Build the Clear Cut victory jingle: a few bright flute notes, once.

Pure auditory ornamentation for the forest Clear Cut! win screen.
Derived from the checked-in First Light module (its flute and pad
instruments are reused); only the order table and one 16-row pattern
are replaced. No loop: the main loop loads it with spcSetMusicLoop(0)
on entering STATE_TRANSITION and the hub theme resumes on exit.

Run from any directory: python tools/music/build_jingle_it.py
"""
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE = os.path.join(ROOT, "game", "res", "pocket_botanica_dawn_flute.it")
OUTPUT = os.path.join(ROOT, "game", "res", "clearcut_jingle.it")

PATTERN_START, PATTERN_END = 0x2DE6, 0x4D70
PATTERN_TABLE, PATTERN_COUNT = 0x248, 18
ROWS = 16
FLUTE, PAD = 10, 11
SPEED, TEMPO = 6, 200

# Fanfare: flute arpeggio up, two bright notes, final C-major chord
# (pad voices enter on the last row and ring out). Notes are
# (row, pitch, duration, volume); one event per (row, channel).
MELODY = [
    (0, "C5", 2, 40), (2, "E5", 2, 41), (4, "G5", 2, 41),
    (6, "C6", 2, 42), (8, "E6", 2, 42), (10, "D6", 2, 41),
    (12, "C6", 4, 42),
]
CHORD = [(1, "C4", 14), (2, "E4", 14), (3, "G4", 14), (4, "C5", 21)]


def pitch(name):
    return int(name[1:]) * 12 + "C D EF G A B".index(name[0])


def note(channel, name, instrument, volume):
    return bytes((0x81 + channel, 0x07, pitch(name), instrument, volume))


def release(channel):
    return bytes((0x81 + channel, 0x01, 0xFF))


def build_pattern():
    events = {}

    def put(row, ev):
        key = (row, ev[0] - 0x81)
        if key not in events or ev[1] != 0x01:  # note beats release
            events[key] = ev

    for row, name, duration, volume in MELODY:
        assert 0 <= row < row + duration <= ROWS
        put(row, note(0, name, FLUTE, volume))
        put(row + duration, release(0))
    for channel, name, volume in CHORD:
        put(12, note(channel, name, PAD, volume))

    rows = []
    for r in range(ROWS):
        row = b"".join(events[k] for k in sorted(events) if k[0] == r)
        rows.append(row + b"\0")
    data = b"".join(rows)
    return struct.pack("<HH4x", len(data), len(rows)) + data


def build():
    with open(SOURCE, "rb") as source:
        module = bytearray(source.read())
    assert module[:4] == b"IMPM" and len(module) == 35471
    counts = struct.unpack_from("<HHHH", module, 32)
    assert counts == (256, 17, 17, 18), counts
    # Channel 0 (flute) pan 100 in the source trips snesmod's surround
    # threshold (pan >= 65 -> CF_SURROUND), phase-inverting the right
    # channel (issue #30). Match the pad channels at 32 instead.
    module[0x40] = 32  # idempotent: source may already carry the fix

    pattern = build_pattern()
    assert len(pattern) <= PATTERN_END - PATTERN_START
    section = pattern + struct.pack("<HH4x", 1, 1) + b"\0"
    module[PATTERN_START:PATTERN_END] = section.ljust(
        PATTERN_END - PATTERN_START, b"\0")
    for i in range(PATTERN_COUNT):
        struct.pack_into("<I", module, PATTERN_TABLE + 4 * i,
                         PATTERN_START if i == 0 else PATTERN_START + len(pattern))
    module[192:448] = bytes([0]) + bytes([0xFF] * 255)
    module[50:52] = bytes((SPEED, TEMPO))
    module[4:30] = b"Clear Cut Jingle".ljust(26, b"\0")
    with open(OUTPUT, "wb") as output:
        output.write(module)
    print("Wrote {} ({} bytes, 16 rows)".format(OUTPUT, len(module)))


if __name__ == "__main__":
    build()
