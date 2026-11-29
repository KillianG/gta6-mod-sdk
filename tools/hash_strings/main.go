package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
	"strings"
)

func joaat(text string) uint32 {
	var hash uint32
	for _, value := range []byte(strings.ToLower(text)) {
		hash += uint32(value)
		hash += hash << 10
		hash ^= hash >> 6
	}
	hash += hash << 3
	hash ^= hash >> 11
	hash += hash << 15
	return hash
}

func main() {
	wanted := make(map[uint32]bool)
	for _, argument := range os.Args[1:] {
		value, err := strconv.ParseUint(strings.TrimPrefix(argument, "0x"), 16, 32)
		if err != nil {
			fmt.Fprintf(os.Stderr, "invalid hash %q: %v\n", argument, err)
			os.Exit(2)
		}
		wanted[uint32(value)] = true
	}
	if len(wanted) == 0 {
		fmt.Fprintln(os.Stderr, "usage: hash_strings HEX_HASH [HEX_HASH...] < strings.txt")
		os.Exit(2)
	}

	scanner := bufio.NewScanner(os.Stdin)
	scanner.Buffer(make([]byte, 4096), 1024*1024)
	for scanner.Scan() {
		text := scanner.Text()
		hash := joaat(text)
		if wanted[hash] {
			fmt.Printf("%08X %s\n", hash, text)
		}
	}
	if err := scanner.Err(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
