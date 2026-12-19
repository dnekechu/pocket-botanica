#!/usr/bin/env python3
"""Build Garden Within, an original, looping theme for Pocket Botanica.

The checked-in First Light module supplies the existing flute and soft sine
pad. Only its patterns and one unused instrument/sample are replaced here.
Run from any directory: python tools/music/build_garden_it.py
"""
import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE = os.path.join(ROOT, "game", "res", "pocket_botanica_dawn_flute.it")
OUTPUT = os.path.join(ROOT, "game", "res", "pocket_botanica_garden.it")

PATTERN_START, PATTERN_END = 0x2DE6, 0x4D70
PATTERN_TABLE, PATTERN_COUNT = 0x248, 18
ROWS_PER_BAR = 16
FLUTE, PAD, PLUCK = 10, 11, 12

# Sixteenth-note grid, four rows per beat. With SNESMOD's timer this is
# ~96 bpm; each eight-bar phrase lasts about 20 seconds.
TEMPO, SPEED = 150, 9

# Six channels: the flute carries a breathing, stepwise tune;
# three low pad voices move by chord; a round bass and a quiet plucked answer
# add motion without a drum track. Notes are (row, pitch, duration, volume).
PHRASES = [
    [
        [(0, "E5", 3, 37), (4, "G5", 4, 40), (10, "A5", 2, 36), (12, "G5", 3, 35)],
        [(0, "D5", 4, 36), (6, "E5", 3, 38), (10, "G5", 5, 39)],
        [(0, "A5", 5, 41), (6, "G5", 3, 36), (10, "E5", 5, 35)],
        [(2, "G5", 3, 36), (6, "E5", 4, 34), (11, "D5", 4, 32)],
        [(0, "C5", 4, 35), (5, "E5", 3, 38), (9, "F5", 3, 39), (12, "A5", 3, 40)],
        [(0, "G5", 6, 39), (8, "E5", 3, 35), (12, "D5", 3, 32)],
        [(0, "F5", 4, 37), (5, "E5", 3, 34), (9, "D5", 5, 33)],
        [(0, "D5", 3, 33), (4, "G5", 5, 38), (10, "B5", 2, 36), (12, "A5", 3, 34)],
    ],
    [
        [(0, "G5", 4, 38), (5, "E5", 3, 35), (9, "D5", 3, 33), (12, "E5", 3, 36)],
        [(0, "D5", 5, 34), (7, "G5", 3, 38), (11, "A5", 4, 39)],
        [(0, "C6", 4, 42), (5, "B5", 3, 38), (9, "A5", 5, 37)],
        [(1, "G5", 5, 36), (8, "E5", 3, 34), (12, "D5", 3, 32)],
        [(0, "F5", 4, 37), (6, "A5", 3, 39), (10, "G5", 4, 36)],
        [(0, "E5", 5, 35), (7, "G5", 3, 37), (11, "E5", 4, 34)],
        [(0, "D5", 4, 34), (5, "F5", 3, 37), (9, "E5", 3, 35), (12, "D5", 3, 33)],
        [(0, "C5", 7, 34), (10, "E5", 4, 32)],
    ],
    [
        [(0, "A5", 4, 39), (5, "C6", 3, 42), (9, "B5", 3, 38), (12, "A5", 3, 36)],
        [(0, "G5", 5, 36), (7, "E5", 3, 34), (11, "G5", 4, 37)],
        [(0, "F5", 5, 36), (7, "A5", 3, 39), (11, "C6", 4, 41)],
        [(0, "B5", 4, 39), (5, "A5", 3, 36), (9, "G5", 5, 35)],
        [(0, "E5", 4, 35), (5, "G5", 3, 38), (9, "A5", 5, 39)],
        [(0, "G5", 4, 36), (6, "E5", 3, 34), (10, "D5", 4, 32)],
        [(0, "F5", 4, 36), (5, "A5", 3, 39), (9, "G5", 3, 36), (12, "F5", 3, 34)],
        [(0, "D5", 4, 33), (5, "G5", 6, 37)],
    ],
    [
        [(0, "E5", 3, 36), (4, "G5", 4, 39), (10, "A5", 2, 36), (12, "G5", 3, 34)],
        [(0, "D5", 4, 34), (6, "E5", 3, 36), (10, "G5", 5, 38)],
        [(0, "A5", 5, 39), (6, "G5", 3, 35), (10, "E5", 5, 34)],
        [(2, "G5", 3, 35), (6, "E5", 4, 33), (11, "D5", 4, 31)],
        [(0, "C5", 4, 33), (5, "E5", 3, 36), (9, "F5", 3, 37), (12, "A5", 3, 38)],
        [(0, "G5", 6, 37), (8, "E5", 3, 33), (12, "D5", 3, 31)],
        [(0, "F5", 4, 34), (6, "D5", 4, 31), (11, "B4", 3, 29)],
        [(0, "C5", 9, 33)],
    ],
]

# Voicings are deliberately close and low, leaving room for the lead.
CHORDS = [
    ("C3", "E3", "G3", "C4"), ("B2", "D3", "G3", "B3"),
    ("A2", "E3", "A3", "C4"), ("E2", "E3", "G3", "B3"),
    ("F2", "F3", "A3", "C4"), ("E2", "E3", "G3", "C4"),
    ("D2", "F3", "A3", "D4"), ("G2", "G3", "B3", "D4"),
    ("C3", "E3", "G3", "C4"), ("B2", "D3", "G3", "B3"),
    ("A2", "E3", "A3", "C4"), ("E2", "E3", "G3", "B3"),
    ("F2", "F3", "A3", "C4"), ("E2", "E3", "G3", "C4"),
    ("D2", "F3", "A3", "D4"), ("G2", "E3", "G3", "C4"),
    ("A2", "E3", "A3", "C4"), ("E2", "E3", "G3", "B3"),
    ("F2", "F3", "A3", "C4"), ("G2", "G3", "B3", "D4"),
    ("C3", "E3", "G3", "C4"), ("E2", "E3", "G3", "B3"),
    ("D2", "F3", "A3", "D4"), ("G2", "G3", "B3", "D4"),
    ("C3", "E3", "G3", "C4"), ("B2", "D3", "G3", "B3"),
    ("A2", "E3", "A3", "C4"), ("E2", "E3", "G3", "B3"),
    ("F2", "F3", "A3", "C4"), ("E2", "E3", "G3", "C4"),
    ("G2", "F3", "G3", "B3"), ("C3", "E3", "G3", "C4"),
]


def pitch(name):
    return int(name[1:]) * 12 + "C D EF G A B".index(name[0])


def note(channel, name, instrument, volume):
    return bytes((0x81 + channel, 0x07, pitch(name), instrument, volume))


def release(channel):
    # A bare note-off lets SNESMOD's envelope release; an instrument or volume
    # on this event would respectively cancel or abruptly cut that release.
    return bytes((0x81 + channel, 0x01, 0xFF))


def build_patterns():
    patterns = []
    for phrase_index, phrase in enumerate(PHRASES):
        # One event per (row, channel): smconv appends every event in a
        # row to the SPC row buffer, but the SPC reader consumes at most
        # one event per channel per row, so a release colliding with the
        # next note on the same row desyncs the whole pattern (garbage
        # flags/commands, sequencer freeze - ISSUES #35). A note
        # retriggers the channel anyway, so notes win over releases.
        events = {}
        def put(row, ev):
            key = (row, ev[0] - 0x81)
            if key not in events or ev[1] != 0x01:  # note beats release
                events[key] = ev
        for bar, melody in enumerate(phrase):
            start = bar * ROWS_PER_BAR
            bass, *chord = CHORDS[phrase_index * 8 + bar]
            for row, name, duration, volume in melody:
                assert 0 <= row < row + duration < ROWS_PER_BAR
                put(start + row, note(0, name, FLUTE, volume))
                put(start + row + duration, release(0))
            for channel, name in enumerate(chord, 1):
                put(start, note(channel, name, PAD, 14))
            put(start, note(4, bass, PAD, 21))
            # A soft offbeat answer rather than a constant arpeggio.
            if bar != 7 or phrase_index != 3:
                put(start + 6, note(5, chord[1], PLUCK, 19))
                put(start + 10, release(5))
            else:
                for channel in range(1, 5):
                    put(start + 12, release(channel))
        rows = []
        for r in range(8 * ROWS_PER_BAR):
            row = b"".join(events[k] for k in sorted(events)
                           if k[0] == r)
            rows.append(row + b"\0")
        data = b"".join(rows)
        patterns.append(struct.pack("<HH4x", len(data), len(rows)) + data)
    return patterns


def build():
    with open(SOURCE, "rb") as source:
        module = bytearray(source.read())
    assert module[:4] == b"IMPM" and len(module) == 35471
    order_count, instrument_count, sample_count, pattern_count = struct.unpack_from(
        "<HHHH", module, 32
    )
    assert (order_count, instrument_count, sample_count, pattern_count) == (256, 17, 17, 18)
    # Channel 0 (flute) pan 100 in the source trips snesmod's surround
    # threshold (pan >= 65 -> CF_SURROUND), which phase-inverts the right
    # channel and cancels the flute in any mono downmix (issue #30).
    # Match the pad channels at 32 instead.
    module[0x40] = 32  # idempotent: source may already carry the fix
    table = 192 + order_count
    instruments = struct.unpack_from("<17I", module, table)
    samples = struct.unpack_from("<17I", module, table + 4 * instrument_count)

    # Reuse an unused slot for a rounded, short-decay pluck. The waveform is
    # synthesized here, not taken from an external soundfont.
    instrument = instruments[PLUCK - 1]
    sample = samples[PLUCK - 1]
    assert module[instrument + 64 + 60 * 2 + 1] == PLUCK
    module[instrument + 20:instrument + 22] = b"\0\0"
    envelope = instrument + 304
    module[envelope:envelope + 6] = bytes((0x05, 4, 0, 0, 2, 2))
    for index, (level, tick) in enumerate(((0, 0), (64, 2), (25, 16), (0, 38))):
        struct.pack_into("<BH", module, envelope + 6 + 3 * index, level, tick)

    length = 264
    wave = bytearray()
    for i in range(length):
        phase = 2 * math.pi * i / 66
        value = math.sin(phase) + 0.18 * math.sin(2 * phase) + 0.05 * math.sin(3 * phase)
        # The inherited IT sample header specifies signed 8-bit PCM.
        wave.append(round(54 * value) & 0xFF)
    pointer = len(module)
    module.extend(wave)
    module[sample + 18] = (module[sample + 18] & ~2) | 0x10
    struct.pack_into("<IIII", module, sample + 48, length, 0, length, 8678)
    struct.pack_into("<I", module, sample + 72, pointer)

    patterns = build_patterns()
    empty_pattern = struct.pack("<HH4x", 1, 1) + b"\0"
    section = b"".join(patterns) + empty_pattern
    assert len(section) <= PATTERN_END - PATTERN_START
    module[PATTERN_START:PATTERN_END] = section.ljust(PATTERN_END - PATTERN_START, b"\0")
    offsets = []
    offset = PATTERN_START
    for pattern in patterns:
        offsets.append(offset)
        offset += len(pattern)
    for i in range(PATTERN_COUNT):
        struct.pack_into("<I", module, PATTERN_TABLE + 4 * i, offsets[i] if i < len(offsets) else offset)
    module[192:448] = bytes(range(len(patterns))) + bytes([0xFF] * (256 - len(patterns)))
    module[50:52] = bytes((SPEED, TEMPO))
    module[4:30] = b"Garden Within".ljust(26, b"\0")
    with open(OUTPUT, "wb") as output:
        output.write(module)
    print("Wrote {} ({} bytes, 32 bars)".format(OUTPUT, len(module)))


if __name__ == "__main__":
    build()
