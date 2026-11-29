"""Print NUL-terminated strings at given VAs (ImageBase 0x140000000) of a PE file."""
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
        out.append((name, va, max(vsize, rsize), rptr, rsize))
    return out


def rva_to_off(sections, rva):
    for name, va, size, rptr, rsize in sections:
        if va <= rva < va + size:
            if rva - va >= rsize:
                return None
            return rptr + (rva - va)
    return None


def main():
    path = sys.argv[1]
    with open(path, "rb") as f:
        data = f.read()
    sections = load_sections(data)
    for arg in sys.argv[2:]:
        va = int(arg, 16)
        rva = va - IMAGE_BASE if va >= IMAGE_BASE else va
        off = rva_to_off(sections, rva)
        if off is None:
            print(f"{arg}: unmapped")
            continue
        end = data.find(b"\0", off, off + 256)
        print(f"{IMAGE_BASE + rva:X}  {data[off:end].decode(errors='replace')!r}")


if __name__ == "__main__":
    main()
