"""Find ASCII strings (>=4 chars) containing any term (case-insensitive). Prints VA and text.
Usage: pe_find_strings.py EXE TERM [TERM...]"""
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


def main():
    path = sys.argv[1]
    terms = [t.lower().encode() for t in sys.argv[2:]]
    with open(path, "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    secs = load_sections(data)
    for name, va, vsize, rptr, rsize in secs:
        if name not in (".rdata", ".data"):
            continue
        buf = bytes(data[rptr:rptr + rsize])
        for m in re.finditer(rb"[\x20-\x7e]{4,}", buf):
            low = m.group().lower()
            if any(t in low for t in terms):
                print(f"{IMAGE_BASE + va + m.start():X} {name} {m.group().decode()}")


if __name__ == "__main__":
    main()
