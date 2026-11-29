"""The local player's weapon component and its equipment slots (build 6AF783D4). Read-only.

Usage: weapon_slots.py [--hwbp]   (--hwbp: print the slot-map addresses to pass to hwbp.py)

Weapon component: the ped component in slot 0x4B (lookup 0x144F3A1D0: kind 3 only; per-entity
count at image+0xABBEECC, u16 index table at image+0xABBEED8, component arrays at image+0xABBEEE8,
entry 0x4B: base +0x4B0, stride +0x4B8). Vtable RVA 0x63786A0, size 0x1930.
Equipment at +0x1410: +0x78 entry pointers, +0x88 byte map slot -> entry index (18 slots, 0xFF =
empty). Entry +0x20 (else +0x70) = the item instance (vtable RVA 0x63EA3F0), whose +0x28 is its
archetype (model info, vtable RVA 0x63E5D10) with +0x20 = model hash. Slot 0 = in hand, the
equipped weapon is the XOR of slots 0 and 1 (0x140C170C0); holstered weapons sit in other slots.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402


def weapon_component(p):
    b = p.base
    info = p.u64(b + 0x0AB56E38)
    handle = p.u32(info + 0x9C)
    per = p.u32(b + 0xABBEECC)
    index = p.u16(p.u64(b + 0xABBEED8) + 2 * ((handle & 0x1FFFF) * per + 0x4B))
    if index == 0xFFFF:
        return None
    arrays = p.u64(b + 0xABBEEE8)
    return p.u64(arrays + 0x4B0) + index * p.u64(arrays + 0x4B8)


def main():
    p = Proc()
    b = p.base
    wc = weapon_component(p)
    if not wc:
        sys.exit("no weapon component (not in game?)")
    equipment = wc + 0x1410
    slot_map = p.read(equipment + 0x88, 0x12)
    entries = p.u64(equipment + 0x78)
    print(f"weapon component {wc:X} (vtable RVA {p.u64(wc) - b:X}); equipment {equipment:X}")
    print(f"slot map at {equipment + 0x88:X}: {slot_map.hex()}  entries at {equipment + 0x78:X} -> {entries:X}")
    for slot, index in enumerate(slot_map):
        if index == 0xFF:
            continue
        entry = p.u64(entries + 8 * index)
        item = p.u64(entry + 0x20) or p.u64(entry + 0x70)
        archetype = p.u64(item + 0x28) if item else 0
        model = p.u32(archetype + 0x20) if archetype else 0
        print(f"  slot {slot:2d}: entry {entry:X} item {item:X} model {model:08X}")
    if "--hwbp" in sys.argv:
        base = equipment + 0x88
        print(f"HWBP {base:X} --also {base + 4:X},{base + 8:X},{base + 12:X}")


if __name__ == "__main__":
    main()
