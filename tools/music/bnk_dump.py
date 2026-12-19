#!/usr/bin/env python3
"""Decode a smconv .bnk soundbank (layout per it2spc.c bank_export/module_export).

Bank layout:
  +0  u16 SourceCount
  +2  u16 ModuleCount
  +4  FIXED 128 x (u16 addr, u8 bank) module table   (384 bytes, unused = 0)
  ... SourceCount x (u16 addr, u8 bank) source table (3 bytes each)
  ... ModuleCount module blobs (each written with write_header=true)
  ... SourceCount source blobs (u16 BRR length + u16 loop + raw BRR, padded)

Module blob (bank export => write_header=true):
  +0  u16 size in halfwords: (end_of_mod - ModuleStart + 1) >> 1
  +2  u16 SourceCount
  +4  u16 SourceList[]            (indices into the bank source table)
  ModuleStart = +4+2*SC:
    InitVol u8, InitTempo u8, InitSpeed u8
    8 x chvol, 8 x cpan
    EchoVolL, EchoVolR, EchoDelay, EchoFeedback, 8 x EchoFIR, EchoEnable (13 B)
    Sequence[200] u8 (255 = end)
    pointer tables, plane-structured:
      pat_lo[64] pat_hi[64] ins_lo[64] ins_hi[64] smp_lo[64] smp_hi[64]
      val = lo | hi<<8 ; offset-from-ModuleStart = val - MODULE_BASE ; 0xFFFF = unused
    pattern data, then instrument data, then sample data.

Instrument: Fadeout, SampleIndex, GlobalVolume, SetPan, EnvLen
            if EnvLen: EnvSustain, EnvLoopStart, EnvLoopEnd,
            EnvLen/4 x node { y u8, duration u8, delta i16le }
Sample:     DefaultVolume u8, GlobalVolume u8, PitchBase u16, DirIdx u8, SetPan u8
Source:     u16 Length, u16 Loop, raw BRR.

Usage: python3 bnk_dump.py bank.bnk [--mod N] [--ins N] [--smp N] [--src N]
"""
import struct
import sys

MODULE_BASE = 0x1A00
MAX_LEN = 200


def seq_orders(d, off):
    seq = d[off:off + MAX_LEN]
    orders = []
    for b in seq:
        if b == 255:
            break
        orders.append(b)
    return orders


def dump_instrument(d, base, off, idx):
    p = base + off
    fadeout, smpidx, gv, setpan, envlen = struct.unpack_from("<BBBBB", d, p)
    line = ("  ins %2d @0x%05X: fade=%3d smp=%2d gv=%3d pan=%3d envlen=%2d"
            % (idx, p, fadeout, smpidx, gv, setpan, envlen))
    print(line)
    if envlen:
        sus, lst, lend = struct.unpack_from("<BBB", d, p + 5)
        print("       sustain=%d loopstart=%d loopend=%d (nodes=%d)"
              % (sus, lst, lend, envlen // 4))
        for i in range(envlen // 4):
            y, dur = struct.unpack_from("<BB", d, p + 8 + 4 * i)
            delta, = struct.unpack_from("<h", d, p + 10 + 4 * i)
            note = ""
            if i == sus // 4:
                note = "  <-- SUSTAIN node"
            if i == lst // 4:
                note += "  <-- LOOP start"
            if i == lend // 4:
                note += "  <-- LOOP end"
            print("       node%d: y=%3d dur=%3d delta=%+6d (Q8 => %+.3f vol/tick)%s"
                  % (i, y, dur, delta, delta / 256.0, note))


def dump_sample(d, base, off, idx):
    p = base + off
    dv, gv, pb, diridx, setpan = struct.unpack_from("<BBHBB", d, p)
    print("  smp %2d @0x%05X: dv=%3d gv=%3d pitchbase=%5d dir=%3d pan=%3d"
          % (idx, p, dv, gv, pb, diridx, setpan))


def main():
    path = sys.argv[1]
    args = sys.argv[2:]
    want_mod, want_src = None, None
    want_ins, want_smp = set(), set()
    i = 0
    while i < len(args):
        if args[i] == "--mod":
            want_mod = int(args[i + 1]); i += 2
        elif args[i] == "--ins":
            want_ins.add(int(args[i + 1])); i += 2
        elif args[i] == "--smp":
            want_smp.add(int(args[i + 1])); i += 2
        elif args[i] == "--src":
            want_src = int(args[i + 1]); i += 2
        else:
            i += 1

    d = open(path, "rb").read()
    nsrc, nmod = struct.unpack_from("<HH", d, 0)
    off = 4
    modtab = []
    for _ in range(128):  # FIXED 128 entries
        a, b = struct.unpack_from("<HB", d, off); off += 3
        modtab.append((a, b))
    used = [(i, a, b) for i, (a, b) in enumerate(modtab) if a or b]
    srctab = []
    for _ in range(nsrc):
        a, b = struct.unpack_from("<HB", d, off); off += 3
        srctab.append((a, b))
    print("bank %s: %d bytes, %d sources, %d modules" % (path, len(d), nsrc, nmod))
    print("module table (used): %s" % used)
    print("source table: %s" % [(i, hex(a), b) for i, (a, b) in enumerate(srctab)])

    # module 0 must start right after the tables; derive the address bias
    tbl_end = 4 + 128 * 3 + nsrc * 3
    first_a = modtab[0][0]
    bias = first_a - tbl_end
    print("table end @0x%X, first module addr 0x%X => bias 0x%X (%s)"
          % (tbl_end, first_a, bias,
             "0x8000 (32k bank)" if bias == 0x8000 else "UNKNOWN - check HiROM"))

    for mi in range(nmod):
        if want_mod is not None and mi != want_mod:
            continue
        a, bnk = modtab[mi]
        moff = a - bias
        size_hw, sc = struct.unpack_from("<HH", d, moff)
        srclist = struct.unpack_from("<%dH" % sc, d, moff + 4)
        ms = moff + 4 + 2 * sc
        iv, tempo, speed = struct.unpack_from("<BBB", d, ms)
        chvol = list(d[ms + 3:ms + 11])
        cpan = list(d[ms + 11:ms + 19])
        echo = list(d[ms + 19:ms + 32])
        orders = seq_orders(d, ms + 32)
        pt = ms + 32 + MAX_LEN
        pat = [d[pt + i] | (d[pt + 64 + i] << 8) for i in range(64)]
        ins = [d[pt + 128 + i] | (d[pt + 128 + 64 + i] << 8) for i in range(64)]
        smp = [d[pt + 256 + i] | (d[pt + 256 + 64 + i] << 8) for i in range(64)]
        pat_u = [(i, v - MODULE_BASE) for i, v in enumerate(pat) if v != 0xFFFF]
        ins_u = [(i, v - MODULE_BASE) for i, v in enumerate(ins) if v != 0xFFFF]
        smp_u = [(i, v - MODULE_BASE) for i, v in enumerate(smp) if v != 0xFFFF]
        print("\nmodule %d @0x%X (bank %d): size=%d B, sources=%d %s"
              % (mi, moff, bnk, size_hw * 2 - 1, sc, list(srclist)))
        print("  initvol=%d tempo=%d speed=%d  orders=%s" % (iv, tempo, speed, orders))
        print("  chvol=%s" % chvol)
        print("  cpan=%s" % cpan)
        print("  echo(VL,VR,delay,fb,FIR[8],en)=%s" % echo)
        print("  patterns: %d used, first @0x%X" % (len(pat_u), ms + pat_u[0][1] if pat_u else 0))
        print("  instruments: %d used, samples: %d used" % (len(ins_u), len(smp_u)))
        for idx, o in ins_u:
            if not want_ins or idx in want_ins:
                dump_instrument(d, ms, o, idx)
        for idx, o in smp_u:
            if not want_smp or idx in want_smp:
                dump_sample(d, ms, o, idx)

    for si in range(nsrc):
        if want_src is not None and si != want_src:
            continue
        a, bnk = srctab[si]
        soff = a - bias
        ln, lp = struct.unpack_from("<HH", d, soff)
        print("source %2d @0x%X: BRR len=%5d loop=%5d head=%s"
              % (si, soff, ln, lp, d[soff + 4:soff + 12].hex(" ")))


if __name__ == "__main__":
    main()