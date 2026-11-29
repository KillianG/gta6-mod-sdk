"""Inspect a text-dictionary entry and its neighbours. Usage: gxt_entry.py VALUE_PTR TABLE_START COUNT"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
from wallet_probe import Proc  # noqa: E402


def cstr(p, a, n=80):
    s = p.read(a, n)
    if not s:
        return None
    return s.split(b"\0")[0].decode("utf-8", "replace")


def main():
    p = Proc()
    value = int(sys.argv[1], 16)
    blob = p.read(value, 0x40)
    print(f"at {value:X}: {blob.hex(' ')}")
    for o in range(0, 0x40, 8):
        q = struct.unpack_from("<Q", blob, o)[0]
        if 0x10000 < q < 0x7FF000000000:
            print(f"  +{o:X} -> {q:X}: {cstr(p, q)!r}")
    print(f"  as text: {cstr(p, value)!r}")
    start, count = int(sys.argv[2], 16), int(sys.argv[3])
    tab = p.read(start, count * 16)
    for i in range(count):
        h, pad, ptr = struct.unpack_from("<IIQ", tab, i * 16)
        text = None
        if 0x10000 < ptr < 0x7FF000000000:
            inner = p.read(ptr, 8)
            if inner:
                q = struct.unpack("<Q", inner)[0]
                text = cstr(p, q) if 0x10000 < q < 0x7FF000000000 else cstr(p, ptr)
        print(f"  {start + i * 16:X}: hash {h:08X} pad {pad:08X} ptr {ptr:X} -> {text!r}")


if __name__ == "__main__":
    main()
