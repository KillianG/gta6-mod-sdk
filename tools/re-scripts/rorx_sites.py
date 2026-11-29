"""List functions containing 32-bit 'rorx r32, r/m32, IMM' (VEX F2.0F3A F0) for given immediates."""
import re, sys, collections
from pe_func import load_sections, load_pdata, find
IMAGE_BASE = 0x140000000
d = open(sys.argv[1], "rb").read()
imms = [int(x, 16) for x in sys.argv[2:]]
secs = load_sections(d)
begins, ends = load_pdata(d, secs)
name, va, vs, rp, rs = next(s for s in secs if s[0] == ".text")
t = d[rp:rp + rs]
funcs = collections.defaultdict(list)
for m in re.finditer(rb"\xC4[\x43\x63\xC3\xE3\x03\x23\x83\xA3]\x7B\xF0", t):
    i = m.end()
    modrm = t[i]; mod = modrm >> 6; rm = modrm & 7
    j = i + 1
    if mod != 3 and rm == 4:
        j += 1
    if mod == 1: j += 1
    elif mod == 2: j += 4
    elif mod == 0 and rm == 5: j += 4
    if t[j] in imms:
        rva = va + m.start()
        fn = find(begins, ends, rva)
        funcs[(IMAGE_BASE + fn[0]) if fn else 0].append((IMAGE_BASE + rva, t[j]))
for f, sites in sorted(funcs.items()):
    print(f"{f:X}: {len(sites)} sites imm {sorted(set(s[1] for s in sites))} first {sites[0][0]:X}")
print(len(funcs), "functions")
