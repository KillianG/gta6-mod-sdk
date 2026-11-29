"""Read-only external probe of the running title (build 6AF783D4) under VIctory.

Usage:
  wallet_probe.py player              -> resolve local player info, ped handle and ped pointer
  wallet_probe.py item ADDR           -> dump a money item (quantity, definition, type hash)
  wallet_probe.py watch ADDR [secs]   -> print the item's quantity whenever it changes
  wallet_probe.py hexdump ADDR LEN    -> raw bytes
Only PROCESS_QUERY_INFORMATION | PROCESS_VM_READ is requested; nothing is written.
"""
import ctypes
import ctypes.wintypes as wt
import struct
import sys
import time

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
TH32CS_SNAPPROCESS = 0x2
TH32CS_SNAPMODULE = 0x8
TH32CS_SNAPMODULE32 = 0x10

k32 = ctypes.WinDLL("kernel32", use_last_error=True)


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.c_void_p), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", ctypes.c_long), ("dwFlags", wt.DWORD), ("szExeFile", wt.WCHAR * 260)]


class MODULEENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("th32ModuleID", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("GlblcntUsage", wt.DWORD), ("ProccntUsage", wt.DWORD), ("modBaseAddr", ctypes.c_void_p),
                ("modBaseSize", wt.DWORD), ("hModule", wt.HMODULE), ("szModule", wt.WCHAR * 256),
                ("szExePath", wt.WCHAR * 260)]


k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.OpenProcess.restype = wt.HANDLE
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                  ctypes.POINTER(ctypes.c_size_t)]


def find_pid():
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    entry = PROCESSENTRY32W()
    entry.dwSize = ctypes.sizeof(entry)
    pid = None
    ok = k32.Process32FirstW(snap, ctypes.byref(entry))
    while ok:
        if entry.szExeFile.lower() == "victory.exe":
            pid = entry.th32ProcessID
        ok = k32.Process32NextW(snap, ctypes.byref(entry))
    k32.CloseHandle(snap)
    return pid


def find_image(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
    entry = MODULEENTRY32W()
    entry.dwSize = ctypes.sizeof(entry)
    ok = k32.Module32FirstW(snap, ctypes.byref(entry))
    found = None
    while ok:
        name = entry.szModule
        if name.startswith("victory-image-") and name.endswith(".dll") and entry.modBaseSize == 0x0B06D000:
            found = (entry.modBaseAddr, entry.modBaseSize, name)
        ok = k32.Module32NextW(snap, ctypes.byref(entry))
    k32.CloseHandle(snap)
    return found


class Proc:
    def __init__(self):
        self.pid = find_pid()
        if not self.pid:
            sys.exit("victory.exe is not running")
        self.h = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, self.pid)
        if not self.h:
            sys.exit(f"OpenProcess failed: {ctypes.get_last_error()}")
        image = find_image(self.pid)
        if not image:
            sys.exit("title image not mapped yet")
        self.base, self.size, self.name = image

    def read(self, addr, size):
        buf = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(self.h, ctypes.c_void_p(addr), buf, size, ctypes.byref(got)) or got.value != size:
            return None
        return buf.raw

    def u16(self, a):
        b = self.read(a, 2)
        return None if b is None else struct.unpack("<H", b)[0]

    def u32(self, a):
        b = self.read(a, 4)
        return None if b is None else struct.unpack("<I", b)[0]

    def u64(self, a):
        b = self.read(a, 8)
        return None if b is None else struct.unpack("<Q", b)[0]

    def i64(self, a):
        b = self.read(a, 8)
        return None if b is None else struct.unpack("<q", b)[0]

    # Mirror of 050AB0D0 / 050AB0F0 (entity from handle), using reads only.
    def entity_from_handle(self, handle):
        if (handle & 0x3E0000) != 0x60000:
            return None, "handle kind mismatch"
        index = handle & 0x1FFFF
        stride = self.u32(self.base + 0x0ABBEECC)
        slots = self.u64(self.base + 0x0ABBEED8)
        table = self.u64(self.base + 0x0ABBEEE8)
        if None in (stride, slots, table):
            return None, "handle tables unreadable"
        slot = self.u16(slots + ((index * stride + 0x26) & 0xFFFFFFFF) * 2)
        if slot is None or slot == 0xFFFF:
            return None, f"slot empty ({slot})"
        item_size = self.u64(table + 0x268)
        item_base = self.u64(table + 0x260)
        entry = slot * item_size + item_base
        return self.u64(entry + 0x18), f"slot={slot} entry={entry:X}"


def cmd_player(p):
    print(f"pid={p.pid} image={p.name} base={p.base:X} size={p.size:X}")
    info = p.u64(p.base + 0x0AB56E38)
    print(f"local player info = {info:X}" if info else f"local player info = {info}")
    if not info:
        return
    handle = p.u32(info + 0x9C)
    print(f"player ped handle = {handle:08X}" if handle is not None else "handle unreadable")
    ped, why = p.entity_from_handle(handle or 0)
    print(f"player ped = {ped:X} ({why})" if ped else f"player ped = None ({why})")
    if ped:
        print(f"  ped[+0x0C]={p.u32(ped + 0x0C):08X} ped[+0x10]={p.u64(ped + 0x10):X}")


def cmd_item(p, addr):
    qty = p.i64(addr + 0x18)
    definition = p.u64(addr + 0x38)
    type_hash = p.u32(definition + 0x08) if definition else None
    variant = p.u32(addr + 0x40)
    print(f"item {addr:X}: qty={qty} def={definition:X} type={type_hash:08X} variant={variant:08X}")


def cmd_watch(p, addr, secs):
    last = None
    end = time.time() + secs
    while time.time() < end:
        qty = p.i64(addr + 0x18)
        if qty != last:
            print(f"{time.strftime('%H:%M:%S')} item {addr:X} qty={qty}", flush=True)
            last = qty
        time.sleep(0.25)


def main():
    p = Proc()
    cmd = sys.argv[1] if len(sys.argv) > 1 else "player"
    if cmd == "player":
        cmd_player(p)
    elif cmd == "item":
        cmd_item(p, int(sys.argv[2], 16))
    elif cmd == "watch":
        cmd_watch(p, int(sys.argv[2], 16), float(sys.argv[3]) if len(sys.argv) > 3 else 600)
    elif cmd == "hexdump":
        a, n = int(sys.argv[2], 16), int(sys.argv[3], 0)
        data = p.read(a, n) or b""
        for i in range(0, len(data), 16):
            chunk = data[i:i + 16]
            print(f"{a + i:X}  {chunk.hex(' ')}")


if __name__ == "__main__":
    main()
