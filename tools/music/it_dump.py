#!/usr/bin/env python3
"""Field-level dump of an Impulse Tracker module, following pvsneslib smconv's
itloader.c parse order exactly. Used to compare pocket_botanica_garden.it
against its unpatched source dawn_flute.it (#30: flute channel silent on
R36S core, fine on PC snes9x -- the .bnk is identical, so we are hunting for
data that drives the SPC player down a core-fragile path).

Usage: python3 it_dump.py file.it [file2.it ...]
       add --events to also print per-pattern event censuses.
"""
import struct
import sys


def rd(d, off, n):
    return d[off:off + n]


def parse_header(d):
    assert rd(d, 0, 4) == b"IMPM", "not an IT file"
    h = {}
    h["title"] = rd(d, 4, 26).rstrip(b"\0").decode("latin1")
    (h["ordlen"], h["nins"], h["nsam"], h["npat"], h["cwt"], h["cmwt"],
     h["flags"], h["special"]) = struct.unpack_from("<HHHHHHHH", d, 0x20)
    h["gv"], h["mv"] = d[0x30], d[0x31]
    h["speed"], h["tempo"] = d[0x32], d[0x33]
    h["msglen"] = struct.unpack_from("<H", d, 0x36)[0]
    h["msgoff"] = struct.unpack_from("<I", d, 0x38)[0]
    h["orders"] = list(rd(d, 0xC0, 256))
    # tables: instruments @0x1C0, samples after that, patterns after that
    t = 0x1C0
    h["ins_table"] = list(struct.unpack_from("<%dI" % h["nins"], d, t)); t += 4 * h["nins"]
    h["sam_table"] = list(struct.unpack_from("<%dI" % h["nsam"], d, t)); t += 4 * h["nsam"]
    h["pat_table"] = list(struct.unpack_from("<%dI" % h["npat"], d, t)); t += 4 * h["npat"]
    return h


def parse_instrument(d, off):
    ins = {}
    ins["name"] = rd(d, off + 4, 12).rstrip(b"\0").decode("latin1")
    ins["nna"], ins["dct"], ins["dca"] = d[off + 17], d[off + 18], d[off + 19]
    ins["fadeout"] = struct.unpack_from("<H", d, off + 20)[0]
    ins["pps"], ins["ppc"] = d[off + 22], d[off + 23]
    ins["gv"], ins["dpan"] = d[off + 24], d[off + 25]
    ins["randvol"], ins["randpan"] = d[off + 26], d[off + 27]
    ins["nsamples"] = d[off + 30]
    ins["iname"] = rd(d, off + 31, 26).rstrip(b"\0").decode("latin1")
    ins["filter_c"], ins["filter_r"] = d[off + 57], d[off + 58]
    ins["notemap60"] = (d[off + 64 + 120], d[off + 64 + 121])  # note, sample
    e = off + 304
    fl = d[e]
    ins["env"] = {
        "flags": fl,
        "enabled": fl & 1, "loop": (fl >> 1) & 1, "sustain": (fl >> 2) & 1,
        "length": d[e + 1], "loopstart": d[e + 2], "loopend": d[e + 3],
        "susstart": d[e + 4], "susend": d[e + 5],
        "nodes": [(d[e + 6 + 3 * i], struct.unpack_from("<H", d, e + 7 + 3 * i)[0])
                  for i in range(25) if d[e + 6 + 3 * i] or struct.unpack_from("<H", d, e + 7 + 3 * i)[0]],
    }
    return ins


def parse_sample(d, off):
    s = {}
    s["name"] = rd(d, off + 4, 12).rstrip(b"\0").decode("latin1")
    s["gv"] = d[off + 17]
    fl = d[off + 18]
    s["flags"] = fl
    s["has"] = fl & 1
    s["bits16"] = (fl >> 1) & 1
    s["stereo"] = (fl >> 2) & 1
    s["compressed"] = (fl >> 3) & 1
    s["loop"] = (fl >> 4) & 1
    s["sustainfl"] = (fl >> 5) & 1
    s["bidiloop"] = (fl >> 6) & 1
    s["bidisus"] = (fl >> 7) & 1
    s["dvol"] = d[off + 19]
    s["sname"] = rd(d, off + 20, 26).rstrip(b"\0").decode("latin1")
    s["convert"] = d[off + 46]
    s["span"] = d[off + 47]
    s["length"], s["loopstart"], s["loopend"], s["c5speed"], s["susstart"], s["susend"] = \
        struct.unpack_from("<IIIIII", d, off + 48)
    s["dataptr"] = struct.unpack_from("<I", d, off + 72)[0]
    if s["has"] and s["dataptr"]:
        n = min(16, max(0, len(d) - s["dataptr"]))
        s["first"] = list(rd(d, s["dataptr"], n))
    else:
        s["first"] = []
    return s


def decode_patterns(d, h, verbose_events=False):
    """Decode every pattern like smconv: rows of (chvar,[mask],cols...) terminated
    by chvar=0. Returns list per pattern: list of (channel, mask, note, instr, vcmd, cmd, param)."""
    out = []
    for p in range(h["npat"]):
        off = h["pat_table"][p]
        if not off:
            out.append(None)
            continue
        dlen, rows = struct.unpack_from("<HH", d, off)
        data = rd(d, off + 8, dlen)
        events = []  # (row, ch, kind, note, instr, vcmd, cmd, param)
        pos = 0
        row = 0
        while pos < len(data) and row < rows:
            chvar = data[pos]; pos += 1
            if chvar == 0:
                row += 1
                continue
            ch = (chvar - 1) & 63
            mask = 0
            if chvar & 0x80:
                mask = data[pos]; pos += 1
                mask = ((mask >> 4) | (mask << 4)) & 0xFF
                mask |= mask >> 4
            note = instr = vcmd = cmd = param = None
            if mask & 16:
                note = data[pos]; pos += 1
            if mask & 32:
                instr = data[pos]; pos += 1
            if mask & 64:
                vcmd = data[pos]; pos += 1
            if mask & 128:
                cmd = data[pos]; pos += 1
                param = data[pos]; pos += 1
            if note is None:
                kind = "cmdonly"
            elif note == 255:
                kind = "noteoff"
            elif note == 254:
                kind = "notecut"
            else:
                kind = "note"
            events.append((row, ch, kind, note, instr, vcmd, cmd, param, mask))
        out.append({"off": off, "dlen": dlen, "rows": rows, "events": events})
    return out


def dump(path, verbose_events=False):
    d = open(path, "rb").read()
    h = parse_header(d)
    print("=" * 78)
    print("FILE %s  (%d bytes, md5 below)" % (path, len(d)))
    import hashlib
    print("  md5: %s" % hashlib.md5(d).hexdigest())
    print("  title=%r orders=%d ins=%d smp=%d pat=%d" %
          (h["title"], h["ordlen"], h["nins"], h["nsam"], h["npat"]))
    print("  speed=%d tempo=%d  gv=%d mv=%d  flags=0x%04x special=0x%04x" %
          (h["speed"], h["tempo"], h["gv"], h["mv"], h["flags"], h["special"]))
    used = [o for o in h["orders"][:h["ordlen"]]]
    print("  order[0:%d] = %s ... (first 0xFF at %d)" %
          (min(16, len(used)), used[:16], h["orders"].index(255) if 255 in h["orders"] else -1))

    print("  -- instruments --")
    for i in range(h["nins"]):
        ins = parse_instrument(d, h["ins_table"][i])
        mark = " <<<" if i + 1 in (10, 11, 12) else ""
        e = ins["env"]
        print("   ins %2d @0x%05X %-14s fade=%3d gv=%3d dpan=3 ndsmp=%d nta=(%d,%d)%s" %
              (i + 1, h["ins_table"][i], ins["iname"][:14], ins["fadeout"], ins["gv"],
               ins["nsamples"], ins["notemap60"][0], ins["notemap60"][1], mark))
        if mark or i + 1 in (10, 11, 12):
            print("        volenv flags=0x%02X (en=%d lp=%d sus=%d) len=%d ls=%d le=%d ss=%d se=%d" %
                  (e["flags"], e["enabled"], e["loop"], e["sustain"], e["length"],
                   e["loopstart"], e["loopend"], e["susstart"], e["susend"]))
            print("        nodes(y,x): %s" % e["nodes"][:10])

    print("  -- samples --")
    for i in range(h["nsam"]):
        s = parse_sample(d, h["sam_table"][i])
        mark = " <<<" if i + 1 in (10, 11, 12) else ""
        print("   smp %2d @0x%05X %-14s flags=0x%02X has=%d b16=%d stereo=%d cmp=%d LOOP=%d sus=%d len=%d lp=%d-%d c5=%d ptr=0x%X%s" %
              (i + 1, h["sam_table"][i], s["sname"][:14], s["flags"], s["has"], s["bits16"],
               s["stereo"], s["compressed"], s["loop"], s["sustainfl"], s["length"],
               s["loopstart"], s["loopend"], s["c5speed"], s["dataptr"], mark))
        if mark:
            print("        first bytes: %s" % s["first"])

    if verbose_events:
        print("  -- pattern event census --")
        pats = decode_patterns(d, h, True)
        for p, pat in enumerate(pats):
            order_use = [o for o in h["orders"][:h["ordlen"]] if o == p]
            if pat is None:
                print("   pat %2d: EMPTY (used at orders %s)" % (p, order_use))
                continue
            census = {}
            for (row, ch, kind, note, instr, vcmd, cmd, param, mask) in pat["events"]:
                key = (ch, kind)
                c = census.setdefault(key, {"n": 0, "notes": set(), "instr": set(), "vol": set(), "cmds": set()})
                c["n"] += 1
                if kind in ("note", "notecut"):
                    c["notes"].add(note)
                if instr is not None:
                    c["instr"].add(instr)
                if vcmd is not None:
                    c["vol"].add(vcmd)
                if cmd is not None:
                    c["cmds"].add((cmd, param))
            print("   pat %2d @0x%05X rows=%d dlen=%d (orders %s)" % (p, pat["off"], pat["rows"], pat["dlen"], order_use))
            for ch in range(6):
                for kind in ("note", "noteoff", "notecut"):
                    c = census.get((ch, kind))
                    if c:
                        print("      ch%d %-8s x%-3d notes=%s instr=%s vol=%s cmds=%s" %
                              (ch, kind, c["n"],
                               sorted(c["notes"])[:12] if c["notes"] else "-",
                               sorted(c["instr"]) if c["instr"] else "-",
                               sorted(c["vol"])[:8] if c["vol"] else "-",
                               sorted(c["cmds"])[:4] if c["cmds"] else "-"))
    return h, d


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    verbose = "--events" in sys.argv
    for p in args:
        dump(p, verbose)
