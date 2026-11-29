"""Resolve vehicle model display names (+0x118) and makers (+0x11C) through the text dictionary."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
from wallet_probe import Proc  # noqa: E402
from gxt_lookup import lookup  # noqa: E402

MODEL_VT = 0x063E5DE0


def main():
    base = int(sys.argv[1], 16)
    groups = int(sys.argv[2]) if len(sys.argv) > 2 else 256
    p = Proc()
    b = p.base
    items = p.u64(p.u64(b + 0x0ABBE7D0))
    seen = {}
    for i in range(700):
        e = items + i * 0x100
        v = p.u64(e)
        if not v or not (b <= v < b + p.size):
            continue
        mi = p.u64(e + 0x20)
        if mi and mi not in seen and p.u64(mi) == b + MODEL_VT:
            seen[mi] = (p.u32(mi + 0x118), p.u32(mi + 0x11C), p.u32(mi + 0x5C) & 0x3FFFFF)
    found_names = found_makers = 0
    for mi, (name_h, maker_h, idx) in sorted(seen.items(), key=lambda kv: kv[1][2]):
        name = lookup(p, base, name_h, groups)
        maker = lookup(p, base, maker_h, groups)
        found_names += name is not None
        found_makers += maker is not None
        print(f"  model {idx:6d}  name {name_h:08X} -> {name!r:32}  maker {maker_h:08X} -> {maker!r}")
    print(f"resolved {found_names}/{len(seen)} names, {found_makers}/{len(seen)} makers")


if __name__ == "__main__":
    main()
