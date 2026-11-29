"""Look up label hashes in the in-memory text dictionary (swiss-table groups of 16 ctrl + 16 slots).
Usage: gxt_lookup.py TABLE_BASE HASH_OR_NAME [...]"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
from wallet_probe import Proc  # noqa: E402

GROUP = 0x110


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def lookup(p, base, h, groups=256):
    g = (h >> 8) & (groups - 1)
    for probe in range(groups):
        a = base + ((g + probe) % groups) * GROUP
        blob = p.read(a, GROUP)
        if not blob:
            return None
        ctrl = blob[:16]
        for i in range(16):
            if ctrl[i] == (h & 0x7F):
                sh, _, ptr = struct.unpack_from("<IIQ", blob, 16 + i * 16)
                if sh == h:
                    text_ptr = p.u64(ptr + 8)
                    raw = p.read(text_ptr, 128) or b""
                    return raw.split(b"\0")[0].decode("utf-8", "replace")
        if 0x80 in ctrl:
            return None
    return None


def main():
    p = Proc()
    base = int(sys.argv[1], 16)
    for arg in sys.argv[2:]:
        h = int(arg, 16) if arg.startswith("0x") else joaat(arg)
        print(f"{arg:20s} {h:08X} -> {lookup(p, base, h)!r}")


if __name__ == "__main__":
    main()
