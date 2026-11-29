"""Map VAs to their .pdata function ranges and optionally disassemble them with objdump.

Usage: pe_func.py EXE [--dis] VA [VA...]
"""
import bisect
import mmap
import struct
import subprocess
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


def load_pdata(data, sections):
    name, va, vsize, rptr, rsize = next(s for s in sections if s[0] == ".pdata")
    count = min(vsize, rsize) // 12
    begins, ends = [], []
    for i in range(count):
        b, e, _u = struct.unpack_from("<III", data, rptr + i * 12)
        if b == 0:
            continue
        begins.append(b)
        ends.append(e)
    order = sorted(range(len(begins)), key=begins.__getitem__)
    return [begins[i] for i in order], [ends[i] for i in order]


def find(begins, ends, rva):
    i = bisect.bisect_right(begins, rva) - 1
    # chained unwind entries can split a function; walk back while contiguous
    if i >= 0 and begins[i] <= rva < ends[i]:
        start, end = begins[i], ends[i]
        j = i
        while j > 0 and ends[j - 1] == begins[j]:
            j -= 1
            start = begins[j]
        k = i
        while k + 1 < len(begins) and begins[k + 1] == ends[k]:
            k += 1
            end = ends[k]
        return begins[i], ends[i]
    return None


def main():
    args = sys.argv[1:]
    exe = args.pop(0)
    dis = False
    if args and args[0] == "--dis":
        dis = True
        args.pop(0)
    with open(exe, "rb") as f:
        data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    sections = load_sections(data)
    begins, ends = load_pdata(data, sections)
    for a in args:
        va = int(a, 16)
        r = find(begins, ends, va - IMAGE_BASE)
        if not r:
            print(f"{va:X}: no .pdata function")
            continue
        s, e = r
        print(f"{va:X}: function {IMAGE_BASE + s:X}-{IMAGE_BASE + e:X} (size {e - s:X})")
        if dis:
            out = subprocess.run(
                ["objdump", "-d", "-M", "intel", "--no-show-raw-insn",
                 f"--start-address=0x{IMAGE_BASE + s:X}", f"--stop-address=0x{IMAGE_BASE + e:X}", exe],
                capture_output=True, text=True).stdout
            lines = out.splitlines()
            body = [l for l in lines if l.startswith("   1")]
            print("\n".join(body))
            print()


if __name__ == "__main__":
    main()
