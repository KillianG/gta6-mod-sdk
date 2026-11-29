// Read-only memory scanner for the running victory.exe (PROCESS_QUERY_INFORMATION | PROCESS_VM_READ).
//
//	scan pair  A B WINDOW OUT           int32/int64 == A with an int32/int64 == B within +-WINDOW bytes
//	scan int   A OUT                    int32 or int64 == A
//	scan f3    XMIN XMAX YMIN YMAX ZMIN ZMAX OUT   float32 triplets inside the box
//	scan f2    XMIN XMAX YMIN YMAX OUT  float32 pairs inside the box
//	scan keep  IN OUT MODE [ARGS]       re-read candidates:
//	       MODE int-eq V | f-moved MIN MAX | f-still TOL | f-near X Y R | changed | same
//	scan show  IN [N]                   print candidates with current values
package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"math"
	"os"
	"strconv"
	"strings"
	"syscall"
	"unsafe"
)

const (
	processQueryInformation = 0x0400
	processVMRead           = 0x0010
	memCommit               = 0x1000
	pageGuard               = 0x100
	pageNoAccess            = 0x01
	th32csSnapProcess       = 0x2
)

type memoryBasicInformation struct {
	BaseAddress       uintptr
	AllocationBase    uintptr
	AllocationProtect uint32
	PartitionID       uint16
	_                 uint16
	RegionSize        uintptr
	State             uint32
	Protect           uint32
	Type              uint32
}

type processEntry32 struct {
	Size            uint32
	Usage           uint32
	ProcessID       uint32
	DefaultHeapID   uintptr
	ModuleID        uint32
	Threads         uint32
	ParentProcessID uint32
	PriClassBase    int32
	Flags           uint32
	ExeFile         [260]uint16
}

var (
	kernel32          = syscall.NewLazyDLL("kernel32.dll")
	openProcess       = kernel32.NewProc("OpenProcess")
	virtualQueryEx    = kernel32.NewProc("VirtualQueryEx")
	readProcessMemory = kernel32.NewProc("ReadProcessMemory")
	createSnapshot    = kernel32.NewProc("CreateToolhelp32Snapshot")
	process32First    = kernel32.NewProc("Process32FirstW")
	process32Next     = kernel32.NewProc("Process32NextW")
	closeHandle       = kernel32.NewProc("CloseHandle")
)

// Candidate: address, kind (0=i32 1=i64 2=f3 3=f2), stored values.
type cand struct {
	addr uint64
	kind uint8
	v    [3]float64
}

func findPID() uint32 {
	snap, _, _ := createSnapshot.Call(th32csSnapProcess, 0)
	defer closeHandle.Call(snap)
	var e processEntry32
	e.Size = uint32(unsafe.Sizeof(e))
	ok, _, _ := process32First.Call(snap, uintptr(unsafe.Pointer(&e)))
	for ok != 0 {
		if syscall.UTF16ToString(e.ExeFile[:]) == "victory.exe" {
			return e.ProcessID
		}
		ok, _, _ = process32Next.Call(snap, uintptr(unsafe.Pointer(&e)))
	}
	return 0
}

func open() uintptr {
	pid := findPID()
	if pid == 0 {
		fail("victory.exe not running")
	}
	h, _, err := openProcess.Call(processQueryInformation|processVMRead, 0, uintptr(pid))
	if h == 0 {
		fail(err.Error())
	}
	return h
}

func read(h uintptr, addr uint64, buf []byte) int {
	var got uintptr
	ok, _, _ := readProcessMemory.Call(h, uintptr(addr), uintptr(unsafe.Pointer(&buf[0])), uintptr(len(buf)), uintptr(unsafe.Pointer(&got)))
	if ok == 0 {
		return 0
	}
	return int(got)
}

// forEachChunk calls fn for each readable committed chunk (with 16 bytes overlap).
func forEachChunk(h uintptr, fn func(base uint64, data []byte)) {
	const chunk = 8 << 20
	buf := make([]byte, chunk+16)
	var addr uintptr
	for {
		var info memoryBasicInformation
		r, _, _ := virtualQueryEx.Call(h, addr, uintptr(unsafe.Pointer(&info)), unsafe.Sizeof(info))
		if r == 0 {
			break
		}
		next := info.BaseAddress + info.RegionSize
		if info.State == memCommit && info.Protect&pageGuard == 0 && info.Protect&pageNoAccess == 0 && info.Protect != 0 {
			for off := uintptr(0); off < info.RegionSize; off += chunk {
				size := uintptr(chunk + 16)
				if rem := info.RegionSize - off; rem < size {
					size = rem
				}
				n := read(h, uint64(info.BaseAddress+off), buf[:size])
				if n > 0 {
					fn(uint64(info.BaseAddress+off), buf[:n])
				}
			}
		}
		if next <= addr {
			break
		}
		addr = next
	}
}

func f32(b []byte, i int) float64 { return float64(math.Float32frombits(binary.LittleEndian.Uint32(b[i:]))) }

func inRange(v, lo, hi float64) bool { return v >= lo && v <= hi && !math.IsNaN(v) }

func save(path string, cs []cand) {
	f, err := os.Create(path)
	check(err)
	w := bufio.NewWriter(f)
	for _, c := range cs {
		binary.Write(w, binary.LittleEndian, c.addr)
		w.WriteByte(c.kind)
		binary.Write(w, binary.LittleEndian, c.v)
	}
	check(w.Flush())
	f.Close()
	fmt.Printf("%d candidates -> %s\n", len(cs), path)
}

func load(path string) []cand {
	f, err := os.Open(path)
	check(err)
	defer f.Close()
	r := bufio.NewReader(f)
	var cs []cand
	for {
		var c cand
		if err := binary.Read(r, binary.LittleEndian, &c.addr); err != nil {
			break
		}
		k, _ := r.ReadByte()
		c.kind = k
		binary.Read(r, binary.LittleEndian, &c.v)
		cs = append(cs, c)
	}
	return cs
}

func current(h uintptr, c cand) (cand, bool) {
	buf := make([]byte, 12)
	out := c
	switch c.kind {
	case 0:
		if read(h, c.addr, buf[:4]) != 4 {
			return out, false
		}
		out.v[0] = float64(int32(binary.LittleEndian.Uint32(buf)))
	case 1:
		if read(h, c.addr, buf[:8]) != 8 {
			return out, false
		}
		out.v[0] = float64(int64(binary.LittleEndian.Uint64(buf)))
	case 2:
		if read(h, c.addr, buf[:12]) != 12 {
			return out, false
		}
		out.v = [3]float64{f32(buf, 0), f32(buf, 4), f32(buf, 8)}
	case 3:
		if read(h, c.addr, buf[:8]) != 8 {
			return out, false
		}
		out.v = [3]float64{f32(buf, 0), f32(buf, 4), 0}
	case 4:
		big := make([]byte, 24)
		if read(h, c.addr, big) != 24 {
			return out, false
		}
		for k := 0; k < 3; k++ {
			out.v[k] = math.Float64frombits(binary.LittleEndian.Uint64(big[k*8:]))
		}
	}
	return out, true
}

func main() {
	if len(os.Args) < 2 {
		fail("usage: see source")
	}
	a := os.Args[2:]
	num := func(i int) float64 { v, err := strconv.ParseFloat(a[i], 64); check(err); return v }
	switch os.Args[1] {
	case "int", "pair":
		h := open()
		A := int64(num(0))
		var B int64
		window := 0
		out := a[1]
		if os.Args[1] == "pair" {
			B = int64(num(1))
			window = int(num(2))
			out = a[3]
		}
		var cs []cand
		forEachChunk(h, func(base uint64, d []byte) {
			for i := 0; i+8 <= len(d); i += 4 {
				k := uint8(255)
				if int64(binary.LittleEndian.Uint64(d[i:])) == A {
					k = 1
				} else if int64(int32(binary.LittleEndian.Uint32(d[i:]))) == A {
					k = 0
				}
				if k == 255 {
					continue
				}
				if os.Args[1] == "pair" {
					found := false
					for j := i - window; j <= i+window && !found; j += 4 {
						if j < 0 || j+4 > len(d) || j == i {
							continue
						}
						if int64(int32(binary.LittleEndian.Uint32(d[j:]))) == B ||
							(j+8 <= len(d) && int64(binary.LittleEndian.Uint64(d[j:])) == B) {
							found = true
						}
					}
					if !found {
						continue
					}
				}
				cs = append(cs, cand{base + uint64(i), k, [3]float64{float64(A)}})
			}
		})
		save(out, cs)
	case "f3", "f2":
		h := open()
		x0, x1, y0, y1 := num(0), num(1), num(2), num(3)
		z0, z1 := 0.0, 0.0
		out := a[4]
		if os.Args[1] == "f3" {
			z0, z1, out = num(4), num(5), a[6]
		}
		var cs []cand
		forEachChunk(h, func(base uint64, d []byte) {
			for i := 0; i+12 <= len(d); i += 4 {
				x := f32(d, i)
				if !inRange(x, x0, x1) {
					continue
				}
				y := f32(d, i+4)
				if !inRange(y, y0, y1) {
					continue
				}
				if os.Args[1] == "f3" {
					z := f32(d, i+8)
					if !inRange(z, z0, z1) {
						continue
					}
					cs = append(cs, cand{base + uint64(i), 2, [3]float64{x, y, z}})
				} else {
					cs = append(cs, cand{base + uint64(i), 3, [3]float64{x, y, 0}})
				}
			}
		})
		save(out, cs)
	case "d3":
		// double-precision triplets inside a box (kind 4)
		h := open()
		x0, x1, y0, y1, z0, z1 := num(0), num(1), num(2), num(3), num(4), num(5)
		var cs []cand
		forEachChunk(h, func(base uint64, d []byte) {
			for i := 0; i+24 <= len(d); i += 8 {
				x := math.Float64frombits(binary.LittleEndian.Uint64(d[i:]))
				if !inRange(x, x0, x1) {
					continue
				}
				y := math.Float64frombits(binary.LittleEndian.Uint64(d[i+8:]))
				if !inRange(y, y0, y1) {
					continue
				}
				z := math.Float64frombits(binary.LittleEndian.Uint64(d[i+16:]))
				if !inRange(z, z0, z1) {
					continue
				}
				cs = append(cs, cand{base + uint64(i), 4, [3]float64{x, y, z}})
			}
		})
		save(a[6], cs)
	case "sector":
		// sector-encoded positions: float x,y,z then int16 sx,sy (kind 2, local values stored)
		h := open()
		sx, sy := int16(num(0)), int16(num(1))
		tag := uint32(uint16(sx)) | uint32(uint16(sy))<<16
		var cs []cand
		forEachChunk(h, func(base uint64, d []byte) {
			for i := 12; i+4 <= len(d); i += 4 {
				if binary.LittleEndian.Uint32(d[i:]) != tag {
					continue
				}
				x, y, z := f32(d, i-12), f32(d, i-8), f32(d, i-4)
				if inRange(x, -64, 64) && inRange(y, -64, 64) && inRange(z, -500, 3000) {
					cs = append(cs, cand{base + uint64(i-12), 2, [3]float64{x, y, z}})
				}
			}
		})
		save(a[2], cs)
	case "str":
		// text search (UTF-8 and UTF-16LE); prints address and surrounding bytes
		h := open()
		needle := []byte(a[0])
		wide := make([]byte, 0, len(needle)*2)
		for _, c := range needle {
			wide = append(wide, c, 0)
		}
		limit := 60
		found := 0
		forEachChunk(h, func(base uint64, d []byte) {
			for _, pat := range [][]byte{needle, wide} {
				for i := 0; i+len(pat) <= len(d) && found < limit; i++ {
					if d[i] != pat[0] {
						continue
					}
					match := true
					for j := 1; j < len(pat); j++ {
						if d[i+j] != pat[j] {
							match = false
							break
						}
					}
					if !match {
						continue
					}
					lo, hi := i-48, i+len(pat)+48
					if lo < 0 {
						lo = 0
					}
					if hi > len(d) {
						hi = len(d)
					}
					ctx := make([]byte, 0, hi-lo)
					for _, c := range d[lo:hi] {
						if c >= 32 && c < 127 {
							ctx = append(ctx, c)
						} else {
							ctx = append(ctx, '.')
						}
					}
					kind := "utf8 "
					if len(pat) == len(wide) && len(wide) != len(needle) && pat[1] == 0 {
						kind = "utf16"
					}
					fmt.Printf("%X %s %s\n", base+uint64(i), kind, string(ctx))
					found++
				}
			}
		})
	case "labels":
		// text-dictionary entries: [u32 hash in set][u32 0][u64 value ptr]; prints "HASH PTR ADDR"
		h := open()
		raw, err := os.ReadFile(a[0])
		check(err)
		set := map[uint32]bool{}
		for _, line := range strings.Fields(string(raw)) {
			v, err := strconv.ParseUint(line, 16, 32)
			if err == nil {
				set[uint32(v)] = true
			}
		}
		forEachChunk(h, func(base uint64, d []byte) {
			for i := 0; i+16 <= len(d); i += 16 {
				key := binary.LittleEndian.Uint32(d[i:])
				if !set[key] || binary.LittleEndian.Uint32(d[i+4:]) != 0 {
					continue
				}
				ptr := binary.LittleEndian.Uint64(d[i+8:])
				if ptr < 0x10000 || ptr >= 0x7FF000000000 || ptr%8 != 0 {
					continue
				}
				fmt.Printf("%08X %X %X\n", key, ptr, base+uint64(i))
			}
		})
	case "keep":
		h := open()
		in, out, mode := a[0], a[1], a[2]
		var kept []cand
		for _, c := range load(in) {
			n, ok := current(h, c)
			if !ok {
				continue
			}
			dx, dy, dz := n.v[0]-c.v[0], n.v[1]-c.v[1], n.v[2]-c.v[2]
			dist := math.Sqrt(dx*dx + dy*dy)
			keep := false
			switch mode {
			case "int-eq":
				keep = n.v[0] == num(3)
			case "f-moved":
				keep = dist >= num(3) && dist <= num(4) && math.Abs(dz) < 50
			case "f-still":
				keep = dist <= num(3) && math.Abs(dz) <= num(3)
			case "f-near":
				ex, ey := n.v[0]-num(3), n.v[1]-num(4)
				keep = math.Sqrt(ex*ex+ey*ey) <= num(5)
			case "changed":
				keep = n.v != c.v
			case "same":
				keep = n.v == c.v
			default:
				fail("unknown mode")
			}
			if keep {
				kept = append(kept, n)
			}
		}
		save(out, kept)
	case "show":
		h := open()
		cs := load(a[0])
		limit := 40
		if len(a) > 1 {
			limit = int(num(1))
		}
		for i, c := range cs {
			if i >= limit {
				fmt.Printf("... %d more\n", len(cs)-limit)
				break
			}
			n, ok := current(h, c)
			if !ok {
				fmt.Printf("%X unreadable\n", c.addr)
				continue
			}
			fmt.Printf("%X k%d stored(%.3f %.3f %.3f) now(%.3f %.3f %.3f)\n", c.addr, c.kind, c.v[0], c.v[1], c.v[2], n.v[0], n.v[1], n.v[2])
		}
	default:
		fail("unknown command")
	}
}

func check(err error) {
	if err != nil {
		fail(err.Error())
	}
}

func fail(msg string) {
	fmt.Fprintln(os.Stderr, msg)
	os.Exit(1)
}
