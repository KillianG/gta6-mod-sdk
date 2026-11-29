"""Print the first N bytes at given VAs as a C initializer. Usage: pe_bytes.py EXE N VA [VA...]"""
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
        vsize, va, rsize, rptr = struct.unpack_from("<IIII", data, off + 8)
        out.append((va, max(vsize, rsize), rptr, rsize))
    return out


def main():
    path, n = sys.argv[1], int(sys.argv[2])
    with open(path, "rb") as f:
        data = f.read()
    secs = load_sections(data)
    for a in sys.argv[3:]:
        rva = int(a, 16) - IMAGE_BASE
        for va, size, rptr, rsize in secs:
            if va <= rva < va + size:
                off = rptr + rva - va
                b = data[off:off + n]
                print(f"0x{rva:08X}: {{{', '.join(f'0x{x:02X}' for x in b)}}}")
                break


if __name__ == "__main__":
    main()
