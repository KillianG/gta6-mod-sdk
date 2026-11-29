"""Search .text for 'mov dword [reg+disp32], imm32' writes of given (disp, imm) pairs.
Usage: find_ctor.py EXE DISP_HEX IMM_HEX [DISP IMM ...]"""
import mmap
import re
import struct
import sys

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
from pe_func import load_sections, load_pdata, find  # noqa: E402

IMAGE_BASE = 0x140000000


def main():
    exe = sys.argv[1]
    pairs = [(int(sys.argv[i], 16), int(sys.argv[i + 1], 16)) for i in range(2, len(sys.argv), 2)]
    with open(exe, "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    sections = load_sections(data)
    begins, ends = load_pdata(data, sections)
    name, va, vsize, rptr, rsize = next(s for s in sections if s[0] == ".text")
    text = bytes(data[rptr:rptr + rsize])
    for disp, imm in pairs:
        tail = struct.pack("<iI", disp, imm)
        hits = set()
        for m in re.finditer(re.escape(tail), text):
            i = m.start()
            # C7 /0 with mod=10 (disp32): C7 80+r <disp32> <imm32>, optional REX.B (41) before C7
            if i >= 2 and text[i - 2] == 0xC7 and 0x80 <= text[i - 1] <= 0x87 and text[i - 1] != 0x84:
                rva = va + i - 2
                fn = find(begins, ends, rva)
                hits.add((IMAGE_BASE + rva, IMAGE_BASE + fn[0] if fn else 0))
            if i >= 3 and text[i - 3] == 0xC7 and text[i - 2] == 0x84:  # SIB form
                rva = va + i - 3
                fn = find(begins, ends, rva)
                hits.add((IMAGE_BASE + rva, IMAGE_BASE + fn[0] if fn else 0))
        print(f"mov [reg+{disp:#x}], {imm:#x}: {len(hits)} hits")
        for at, fn in sorted(hits)[:20]:
            print(f"   at {at:X} in function {fn:X}")


if __name__ == "__main__":
    main()
