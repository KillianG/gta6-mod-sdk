package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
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
)

type memoryBasicInformation struct {
	BaseAddress       uintptr
	AllocationBase   uintptr
	AllocationProtect uint32
	PartitionID      uint16
	_                uint16
	RegionSize       uintptr
	State            uint32
	Protect          uint32
	Type             uint32
}

var (
	kernel32           = syscall.NewLazyDLL("kernel32.dll")
	openProcess        = kernel32.NewProc("OpenProcess")
	closeHandle        = kernel32.NewProc("CloseHandle")
	virtualQueryEx     = kernel32.NewProc("VirtualQueryEx")
	readProcessMemory  = kernel32.NewProc("ReadProcessMemory")
)

func main() {
	if len(os.Args) != 5 || (os.Args[1] != "snapshot" && os.Args[1] != "filter") {
		fmt.Fprintln(os.Stderr, "usage: live_value_scan <snapshot|filter> PID VALUE ADDRESS_FILE")
		os.Exit(2)
	}
	pid, err := strconv.ParseUint(os.Args[2], 10, 32)
	check(err)
	value, err := strconv.ParseInt(os.Args[3], 10, 64)
	check(err)
	handle, _, callErr := openProcess.Call(processQueryInformation|processVMRead, 0, uintptr(pid))
	if handle == 0 {
		check(callErr)
	}
	defer closeHandle.Call(handle)

	if os.Args[1] == "snapshot" {
		check(snapshot(handle, value, os.Args[4]))
	} else {
		check(filter(handle, value, os.Args[4]))
	}
}

func snapshot(handle uintptr, value int64, path string) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	defer file.Close()
	writer := bufio.NewWriter(file)
	defer writer.Flush()

	needle32 := uint32(value)
	needle64 := uint64(value)
	const chunkSize = 1 << 20
	buffer := make([]byte, chunkSize)
	var address uintptr
	count := 0
	for {
		var info memoryBasicInformation
		result, _, _ := virtualQueryEx.Call(handle, address, uintptr(unsafe.Pointer(&info)), unsafe.Sizeof(info))
		if result == 0 {
			break
		}
		next := info.BaseAddress + info.RegionSize
		if info.State == memCommit && info.Protect&pageGuard == 0 && info.Protect&pageNoAccess == 0 {
			for offset := uintptr(0); offset < info.RegionSize; offset += chunkSize {
				size := uintptr(chunkSize)
				if remaining := info.RegionSize - offset; remaining < size {
					size = remaining
				}
				var read uintptr
				ok, _, _ := readProcessMemory.Call(handle, info.BaseAddress+offset, uintptr(unsafe.Pointer(&buffer[0])), size, uintptr(unsafe.Pointer(&read)))
				if ok == 0 || read < 4 {
					continue
				}
				for index := uintptr(0); index+4 <= read; index += 4 {
					kind := "i32"
					match := binary.LittleEndian.Uint32(buffer[index:index+4]) == needle32
					if index+8 <= read && binary.LittleEndian.Uint64(buffer[index:index+8]) == needle64 {
						kind = "i64"
						match = true
					}
					if match {
						fmt.Fprintf(writer, "%X %s\n", info.BaseAddress+offset+index, kind)
						count++
					}
				}
			}
		}
		if next <= address {
			break
		}
		address = next
	}
	fmt.Printf("snapshot candidates: %d\n", count)
	return nil
}

func filter(handle uintptr, value int64, path string) error {
	file, err := os.Open(path)
	if err != nil {
		return err
	}
	defer file.Close()
	needle32 := uint32(value)
	needle64 := uint64(value)
	buffer := make([]byte, 8)
	count := 0
	scanner := bufio.NewScanner(file)
	for scanner.Scan() {
		parts := strings.Fields(scanner.Text())
		if len(parts) != 2 {
			continue
		}
		address, err := strconv.ParseUint(parts[0], 16, 64)
		if err != nil {
			continue
		}
		size := uintptr(4)
		if parts[1] == "i64" {
			size = 8
		}
		var read uintptr
		ok, _, _ := readProcessMemory.Call(handle, uintptr(address), uintptr(unsafe.Pointer(&buffer[0])), size, uintptr(unsafe.Pointer(&read)))
		match := ok != 0 && read == size && binary.LittleEndian.Uint32(buffer[:4]) == needle32
		if parts[1] == "i64" {
			match = ok != 0 && read == size && binary.LittleEndian.Uint64(buffer) == needle64
		}
		if match {
			fmt.Printf("0x%X %s\n", address, parts[1])
			count++
		}
	}
	if err := scanner.Err(); err != nil {
		return err
	}
	fmt.Printf("remaining candidates: %d\n", count)
	return nil
}

func check(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
