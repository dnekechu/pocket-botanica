#!/usr/bin/env python3
"""Produce a muted variant of an .it by dropping every packet on one channel.

Used for the #30 causal A/B: strip the flute channel (ch0), rebuild, and
capture headless; diffing against the full capture isolates exactly what the
flute contributed.

Layout-preserving rewrite: all original bytes are kept verbatim; the new
(ch-stripped) pattern data (each = u16 dlen + u16 rows + row bytes) is APPENDED
after the original file, and only the pattern-table entries (in the header) are
repointed. Instrument and sample data are never touched, so their absolute
pointers stay valid. Trailing original pattern bytes become unreachable dead
data (harmless to smconv).

Usage: python3 it_strip_ch.py IN.it OUT.it CHANNEL   (CHANNEL = 0-based)
"""
import struct
import sys

sys.path.insert(0, __file__.rsplit("/", 1)[0])
import it_dump  # noqa: E402


def walk_rows(data, rows):
    """Return list of rows; each row = list of (ch, raw_packet_bytes)."""
    out = []
    cur = []
    pos = 0
    n = 0
    while pos < len(data) and n < rows:
        chvar = data[pos]
        start = pos
        pos += 1
        if chvar == 0:
            out.append(cur)
            cur = []
            n += 1
            continue
        ch = (chvar - 1) & 63
        kind = "cmdonly"
        if chvar & 0x80:
            pos += 1  # mask byte
            mask = data[pos - 1]
            mask = ((mask >> 4) | (mask << 4)) & 0xFF
            mask |= mask >> 4
            note = None
            if mask & 16:
                note = data[pos]; pos += 1
            if mask & 32:
                pos += 1
            if mask & 64:
                pos += 1
            if mask & 128:
                pos += 2
            if note is not None:
                kind = "noteoff" if note == 255 else ("notecut" if note == 254 else "note")
        cur.append((ch, kind, data[start:pos]))
    if cur:
        out.append(cur)
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    kind_set = None
    if "--kind" in sys.argv:
        kind_set = set(sys.argv[sys.argv.index("--kind") + 1].split(","))
        args = [a for a in args if a not in kind_set]
    src, dst, chan = args[0], args[1], int(args[2])
    d = open(src, "rb").read()
    h = it_dump.parse_header(d)
    t_pat = 0x1C0 + 4 * h["nins"] + 4 * h["nsam"]

    new = bytearray(d)
    base = len(new)
    for p in range(h["npat"]):
        off = h["pat_table"][p]
        if not off:
            struct.pack_into("<I", new, t_pat + 4 * p, 0)
            continue
        dlen, rows = struct.unpack_from("<HH", d, off)
        rowlist = walk_rows(d[off + 8:off + 8 + dlen], rows)
        blob = bytearray()
        for row in rowlist:
            for ch, kind, raw in row:
                if ch == chan and (kind_set is None or kind in kind_set):
                    continue  # drop this packet
                blob += raw
            blob += b"\x00"
        # Pattern records carry an 8-byte header (dlen, rows, +4 reserved);
        # keep it verbatim and patch only dlen so row data stays at off+8.
        hdr = bytearray(d[off:off + 8])
        struct.pack_into("<H", hdr, 0, len(blob))
        new += hdr + blob
        struct.pack_into("<I", new, t_pat + 4 * p, base)
        base = len(new)

    open(dst, "wb").write(bytes(new))
    print("wrote %s: dropped ch%d, %d patterns repointed" % (dst, chan, h["npat"]))


if __name__ == "__main__":
    main()