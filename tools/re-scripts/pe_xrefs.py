"""Find references to target VAs in a PE (ImageBase 0x140000000).

Usage:
  pe_xrefs.py EXE ptr  VA [VA...]   -> 8-byte absolute pointers to VA anywhere in the file (vtables, tables)
  pe_xrefs.py EXE rip  VA [VA...]   -> RIP-relative disp32 references in .text (lea/mov/call/jmp/cmp...)
  pe_xrefs.py EXE call VA [VA...]   -> E8/E9 rel32 call/jmp to VA
"""
import mmap
import re
import struct
import sys

IMAGE_BASE = 0x140000000


def load_sections(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    sec = pe + 24 + opt_size
    out = []
    for i in range(nsec):
        off = sec + i * 40
        name = data[off:off + 8].rstrip(b"\0").decode(errors="replace")
        vsize, va, rsize, rptr = struct.unpack_from("<IIII", data, off + 8)
        out.append((name, va, vsize, rptr, rsize))
    return out


def off_to_va(sections, off):
    for name, va, vsize, rptr, rsize in sections:
        if rptr <= off < rptr + rsize:
            return IMAGE_BASE + va + (off - rptr), name
    return None, None


def main():
    path, mode = sys.argv[1], sys.argv[2]
    targets = [int(a, 16) for a in sys.argv[3:]]
    with open(path, "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    sections = load_sections(data)
    text = next(s for s in sections if s[0] == ".text")
    _, tva, _, trptr, trsize = text

    if mode == "ptr":
        for t in targets:
            needle = struct.pack("<Q", t)
            pos = data.find(needle)
            while pos != -1:
                va, name = off_to_va(sections, pos)
                print(f"ptr  {t:X} <- {va:X} ({name})" if va else f"ptr {t:X} <- fileoff {pos:X}")
                pos = data.find(needle, pos + 1)
        return

    tset = set(targets)
    if mode == "call":
        pat = re.compile(rb"[\xE8\xE9]", re.S)
        mv = memoryview(data)[trptr:trptr + trsize]
        buf = bytes(mv)
        for m in pat.finditer(buf):
            i = m.start()
            if i + 5 > len(buf):
                break
            disp = struct.unpack_from("<i", buf, i + 1)[0]
            src = IMAGE_BASE + tva + i
            dst = src + 5 + disp
            if dst in tset:
                kind = "call" if buf[i] == 0xE8 else "jmp "
                print(f"{kind} {dst:X} <- {src:X}")
        return

    if mode == "rip":
        # Brute force: every 4-byte window treated as a disp32 whose instruction ends 0..5 bytes later
        # (trailing imm8/imm32). Report the window position; verify with objdump afterwards.
        buf = bytes(memoryview(data)[trptr:trptr + trsize])
        base = IMAGE_BASE + tva
        n = len(buf)
        lo, hi = min(tset) - 8, max(tset) + 8
        unpack = struct.unpack_from
        hits = []
        for m in re.finditer(rb"[\x05\x0D\x15\x1D\x25\x2D\x35\x3D]", buf):
            i = m.start()  # modrm position
            if i + 5 > n:
                break
            end = base + i + 5 + unpack("<i", buf, i + 1)[0]
            if end + 4 < lo or end > hi:
                continue
            for tail in (0, 1, 2, 4):
                if end + tail in tset:
                    hits.append((end + tail, base + i, tail))
        for t, loc, tail in sorted(hits):
            print(f"rip  {t:X} <- modrm@{loc:X} (imm bytes {tail})")
        return


if __name__ == "__main__":
    main()
