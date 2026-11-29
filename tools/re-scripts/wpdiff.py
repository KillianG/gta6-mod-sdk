"""Diff .data snapshots, excluding offsets that changed between two noise snapshots.
Usage: wpdiff.py NOISE_A NOISE_B BEFORE AFTER [more noise snaps...]"""
import os
import struct
import sys

SNAPS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "snaps")


def load(name):
    with open(os.path.join(SNAPS, name + ".bin"), "rb") as f:
        addr = struct.unpack("<Q", f.read(8))[0]
        return addr, f.read()


def main():
    na, nb, before, after = sys.argv[1:5]
    base, a = load(na)
    _, b = load(nb)
    _, c = load(before)
    _, d = load(after)
    extra = [load(n)[1] for n in sys.argv[5:]]
    noisy = set()
    for i in range(0, len(a) - 3, 4):
        if a[i:i + 4] != b[i:i + 4] or b[i:i + 4] != c[i:i + 4] or any(e[i:i + 4] != c[i:i + 4] for e in extra):
            noisy.add(i)
    print(f"noisy dwords: {len(noisy)}")
    rows = []
    for i in range(0, len(c) - 3, 4):
        if c[i:i + 4] != d[i:i + 4] and i not in noisy:
            rows.append(i)
    print(f"changed (not noise): {len(rows)}")
    if os.environ.get("WORLD_ONLY"):
        rows = [i for i in rows if 50 < abs(struct.unpack_from("<f", d, i)[0]) < 20000]
        print(f"world-range floats among them: {len(rows)}")
    for i in rows[:300]:
        fc, fd = struct.unpack_from("<f", c, i)[0], struct.unpack_from("<f", d, i)[0]
        ic, idd = struct.unpack_from("<i", c, i)[0], struct.unpack_from("<i", d, i)[0]
        mark = "  <== world-range float" if 50 < abs(fd) < 20000 else ""
        print(f"RVA {0x067E2000 + i:08X}  f {fc:12.3f} -> {fd:12.3f}   i {ic} -> {idd}{mark}")


if __name__ == "__main__":
    main()
