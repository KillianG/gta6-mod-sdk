"""Catch which instructions write a memory address, using a hardware data breakpoint.

Usage: hwbp.py ADDR [SECONDS] [--poke DX]
Attaches as a debugger (kill-on-exit disabled), sets DR0 write-watch (4 bytes) on every thread,
optionally offsets the float at ADDR by DX to provoke the game's own rewrite, logs each writer
(RIP after the write + registers), then clears DR7 everywhere and detaches.
"""
import ctypes
import ctypes.wintypes as wt
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wallet_probe import Proc  # noqa: E402

k32 = ctypes.WinDLL("kernel32", use_last_error=True)

DBG_CONTINUE = 0x00010002
DBG_EXCEPTION_NOT_HANDLED = 0x80010001
EXCEPTION_DEBUG_EVENT, CREATE_THREAD_DEBUG_EVENT, CREATE_PROCESS_DEBUG_EVENT = 1, 2, 3
EXIT_THREAD_DEBUG_EVENT, EXIT_PROCESS_DEBUG_EVENT, LOAD_DLL_DEBUG_EVENT = 4, 5, 6
EXCEPTION_SINGLE_STEP, EXCEPTION_BREAKPOINT = 0x80000004, 0x80000003
THREAD_ALL = 0x1FFFFF
TH32CS_SNAPTHREAD = 0x4
CONTEXT_AMD64 = 0x100000
CONTEXT_ALL_X = CONTEXT_AMD64 | 0x1F


class M128A(ctypes.Structure):
    _fields_ = [("Low", ctypes.c_ulonglong), ("High", ctypes.c_longlong)]


class CONTEXT(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ("P1Home", "P2Home", "P3Home", "P4Home", "P5Home", "P6Home")] + [
        ("ContextFlags", wt.DWORD), ("MxCsr", wt.DWORD),
        ("SegCs", wt.WORD), ("SegDs", wt.WORD), ("SegEs", wt.WORD), ("SegFs", wt.WORD), ("SegGs", wt.WORD),
        ("SegSs", wt.WORD), ("EFlags", wt.DWORD)] + [
        (n, ctypes.c_ulonglong) for n in ("Dr0", "Dr1", "Dr2", "Dr3", "Dr6", "Dr7", "Rax", "Rcx", "Rdx", "Rbx",
                                          "Rsp", "Rbp", "Rsi", "Rdi", "R8", "R9", "R10", "R11", "R12", "R13",
                                          "R14", "R15", "Rip")] + [
        ("FltSave", ctypes.c_byte * 512), ("VectorRegister", M128A * 26), ("VectorControl", ctypes.c_ulonglong)] + [
        (n, ctypes.c_ulonglong) for n in ("DebugControl", "LastBranchToRip", "LastBranchFromRip",
                                          "LastExceptionToRip", "LastExceptionFromRip")]


assert ctypes.sizeof(CONTEXT) == 0x4D0


class DEBUG_EVENT(ctypes.Structure):
    _fields_ = [("code", wt.DWORD), ("pid", wt.DWORD), ("tid", wt.DWORD), ("_pad", wt.DWORD),
                ("u", ctypes.c_ubyte * 168)]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", ctypes.c_long), ("tpDeltaPri", ctypes.c_long),
                ("dwFlags", wt.DWORD)]


k32.OpenThread.restype = wt.HANDLE
k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.OpenProcess.restype = wt.HANDLE
k32.WriteProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                   ctypes.POINTER(ctypes.c_size_t)]

_ctx_buf = ctypes.create_string_buffer(ctypes.sizeof(CONTEXT) + 16)
_ctx_addr = (ctypes.addressof(_ctx_buf) + 15) & ~15


def ctx():
    c = CONTEXT.from_address(_ctx_addr)
    ctypes.memset(_ctx_addr, 0, ctypes.sizeof(CONTEXT))
    return c


EXEC_MODE = "--exec" in sys.argv


EXTRA = [int(a, 16) for a in sys.argv[sys.argv.index("--also") + 1].split(",")] if "--also" in sys.argv else []


def set_dr(h_thread, addr, enable):
    c = ctx()
    c.ContextFlags = CONTEXT_AMD64 | 0x10
    if not k32.GetThreadContext(h_thread, ctypes.byref(c)):
        return False
    addrs = ([addr] + EXTRA)[:4]
    for i in range(4):
        setattr(c, f"Dr{i}", addrs[i] if enable and i < len(addrs) else 0)
    dr7 = c.Dr7 & ~(0xFF | (0xFFFF << 16))
    if enable:
        for i in range(len(addrs)):
            # L(i) + (execute: RW=00 LEN=00) or (write: RW=01, LEN=11 -> 4 bytes)
            dr7 |= 1 << (2 * i)
            if not EXEC_MODE:
                dr7 |= (0b01 | (0b11 << 2)) << (16 + 4 * i)
    c.Dr7 = dr7
    c.Dr6 = 0
    return bool(k32.SetThreadContext(h_thread, ctypes.byref(c)))


def threads(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    te = THREADENTRY32()
    te.dwSize = ctypes.sizeof(te)
    out = []
    ok = k32.Thread32First(snap, ctypes.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid:
            out.append(te.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(te))
    k32.CloseHandle(snap)
    return out


def main():
    addr = int(sys.argv[1], 16)
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 and not sys.argv[2].startswith("--") else 6.0
    poke = float(sys.argv[sys.argv.index("--poke") + 1]) if "--poke" in sys.argv else None
    p = Proc()
    pid = p.pid
    handles = {}
    if not k32.DebugActiveProcess(pid):
        sys.exit(f"DebugActiveProcess failed: {ctypes.get_last_error()}")
    k32.DebugSetProcessKillOnExit(False)
    hits = {}
    hits_needed = [6]
    armed = False
    ev = DEBUG_EVENT()
    start = time.time()
    poked = False
    try:
        while time.time() - start < seconds:
            if not k32.WaitForDebugEvent(ctypes.byref(ev), 100):
                if armed and poke is not None and not poked:
                    x = struct.unpack("<f", p.read(addr, 4))[0]
                    wh = k32.OpenProcess(0x28, False, pid)
                    k32.WriteProcessMemory(wh, ctypes.c_void_p(addr), struct.pack("<f", x + poke), 4, None)
                    k32.CloseHandle(wh)
                    poked = True
                    print(f"poked {addr:X}: {x:.2f} -> {x + poke:.2f}", flush=True)
                continue
            status = DBG_CONTINUE
            u = bytes(ev.u)
            if ev.code == CREATE_PROCESS_DEBUG_EVENT:
                hfile = struct.unpack_from("<Q", u, 0)[0]
                if hfile:
                    k32.CloseHandle(wt.HANDLE(hfile))
            elif ev.code == LOAD_DLL_DEBUG_EVENT:
                hfile = struct.unpack_from("<Q", u, 0)[0]
                if hfile:
                    k32.CloseHandle(wt.HANDLE(hfile))
            elif ev.code == CREATE_THREAD_DEBUG_EVENT and armed:
                h = k32.OpenThread(THREAD_ALL, False, ev.tid)
                if h:
                    set_dr(h, addr, True)
                    handles[ev.tid] = h
            elif ev.code == EXCEPTION_DEBUG_EVENT:
                code = struct.unpack_from("<I", u, 0)[0]
                if code == EXCEPTION_BREAKPOINT and not armed:
                    # initial attach break: arm every thread
                    for tid in threads(pid):
                        h = k32.OpenThread(THREAD_ALL, False, tid)
                        if h:
                            handles[tid] = h
                            set_dr(h, addr, True)
                    armed = True
                    print(f"armed DR0 on {len(handles)} threads", flush=True)
                elif code == EXCEPTION_SINGLE_STEP:
                    h = handles.get(ev.tid) or k32.OpenThread(THREAD_ALL, False, ev.tid)
                    c = ctx()
                    c.ContextFlags = CONTEXT_ALL_X
                    k32.GetThreadContext(h, ctypes.byref(c))
                    if c.Dr6 & 0xF:
                        rip = c.Rip
                        if "--mod-range" in sys.argv:
                            lo, hi = (int(v, 16) for v in sys.argv[sys.argv.index("--mod-range") + 1].split("-"))
                            regs_all = [getattr(c, n) for n in ("Rax", "Rbx", "Rcx", "Rdx", "Rsi", "Rdi", "R8",
                                                                "R9", "R12", "R13", "R14", "R15")]
                            if any(lo <= v < hi for v in regs_all):
                                rva = rip - p.base
                                print(f"OUR SPAWN hit at RVA {rva:X} (Dr6={c.Dr6 & 0xF:#x}) rsi={c.Rsi:X} rcx={c.Rcx:X} "
                                      f"rax={c.Rax:X} rdi={c.Rdi:X}", flush=True)
                        if rip not in hits:
                            regs = {n: getattr(c, n) for n in ("Rax", "Rbx", "Rcx", "Rdx", "Rsi", "Rdi", "Rbp",
                                                               "Rsp", "R8", "R9", "R10", "R11", "R12", "R13",
                                                               "R14", "R15")}
                            hits[rip] = (ev.tid, regs, 0)
                            rva = rip - p.base if p.base <= rip < p.base + p.size else None
                            where = f"RVA {rva:X} (VA {0x140000000 + rva:X})" if rva is not None else f"{rip:X}"
                            print(f"WRITE by tid {ev.tid} at {where}", flush=True)
                            print("   " + " ".join(f"{k}={v:X}" for k, v in regs.items()), flush=True)
                            stack = p.read(c.Rsp, 0x400) or b""
                            rets = []
                            for so in range(0, len(stack) - 7, 8):
                                q = struct.unpack_from("<Q", stack, so)[0]
                                if p.base + 0x1000 <= q < p.base + 0x05F41000:
                                    rets.append(f"+{so:X}:{q - p.base:X}")
                            print("   stack code refs (RVA): " + " ".join(rets[:16]), flush=True)
                        tid, regs, n = hits[rip]
                        hits[rip] = (tid, regs, n + 1)
                        if "--dump" in sys.argv and n == 0:
                            i = sys.argv.index("--dump")
                            reg, length, path = sys.argv[i + 1], int(sys.argv[i + 2], 0), sys.argv[i + 3]
                            src = getattr(c, reg.capitalize())
                            blob = p.read(src, length) or b""
                            with open(path, "wb") as f:
                                f.write(struct.pack("<Q", src) + blob)
                            print(f"   dumped {len(blob):#x} bytes at {reg}={src:X} -> {path}", flush=True)
                            hits_needed[0] = 1
                        c.Dr6 = 0
                        if EXEC_MODE:
                            c.EFlags |= 0x10000  # RF: resume past the execute breakpoint
                            c.ContextFlags = CONTEXT_AMD64 | 0x11
                        else:
                            c.ContextFlags = CONTEXT_AMD64 | 0x10
                        k32.SetThreadContext(h, ctypes.byref(c))
                    else:
                        status = DBG_EXCEPTION_NOT_HANDLED
                else:
                    status = DBG_EXCEPTION_NOT_HANDLED
            k32.ContinueDebugEvent(ev.pid, ev.tid, status)
            if len(hits) >= hits_needed[0]:
                break
    finally:
        # 1) freeze every thread we know (plus any we missed), 2) clear DR0/DR7 everywhere,
        # 3) drain in-flight events with a quiet period, 4) resume, drain again, 5) detach.
        for tid in threads(pid):
            if tid not in handles:
                h = k32.OpenThread(THREAD_ALL, False, tid)
                if h:
                    handles[tid] = h
        for h in handles.values():
            k32.SuspendThread(h)
        for h in handles.values():
            set_dr(h, addr, False)

        def drain(quiet_ms, max_ms=1500):
            # The title raises first-chance exceptions continuously (VIctory's write watch), so a quiet
            # period may never come: stop after max_ms regardless. DR7 is already clear by then.
            last = time.time()
            begun = last
            while (time.time() - last) * 1000 < quiet_ms and (time.time() - begun) * 1000 < max_ms:
                if not k32.WaitForDebugEvent(ctypes.byref(ev), 50):
                    continue
                last = time.time()
                u = bytes(ev.u)
                code = struct.unpack_from("<I", u, 0)[0] if ev.code == EXCEPTION_DEBUG_EVENT else 0
                if ev.code in (CREATE_PROCESS_DEBUG_EVENT, LOAD_DLL_DEBUG_EVENT):
                    hfile = struct.unpack_from("<Q", u, 0)[0]
                    if hfile:
                        k32.CloseHandle(wt.HANDLE(hfile))
                if ev.code == CREATE_THREAD_DEBUG_EVENT:
                    h = k32.OpenThread(THREAD_ALL, False, ev.tid)
                    if h:
                        set_dr(h, addr, False)
                        k32.CloseHandle(h)
                status = DBG_CONTINUE
                if ev.code == EXCEPTION_DEBUG_EVENT and code not in (EXCEPTION_SINGLE_STEP, EXCEPTION_BREAKPOINT):
                    status = DBG_EXCEPTION_NOT_HANDLED
                k32.ContinueDebugEvent(ev.pid, ev.tid, status)

        drain(400)
        for h in handles.values():
            k32.ResumeThread(h)
        drain(800)
        ok = k32.DebugActiveProcessStop(pid)
        for h in handles.values():
            k32.CloseHandle(h)
        print(f"detached={bool(ok)}; writers: " + ", ".join(f"{r:X} x{n}" for r, (_, _, n) in hits.items()))


if __name__ == "__main__":
    main()
