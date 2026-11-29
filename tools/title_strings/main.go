package main

import (
	"debug/pe"
	"fmt"
	"os"
	"strings"
)

func main() {
	if len(os.Args) < 3 {
		fmt.Fprintln(os.Stderr, "usage: title_strings PE_FILE TERM [TERM...]")
		os.Exit(2)
	}
	data, err := os.ReadFile(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	image, err := pe.Open(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer image.Close()
	terms := make([]string, 0, len(os.Args)-2)
	for _, term := range os.Args[2:] {
		terms = append(terms, strings.ToLower(term))
	}
	emit := func(offset int, encoding, text string) {
		lower := strings.ToLower(text)
		for _, term := range terms {
			if strings.Contains(lower, term) {
				fmt.Printf("%08X %-5s %s\n", fileOffsetToRVA(image, uint32(offset)), encoding, text)
				return
			}
		}
	}
	for start := 0; start < len(data); {
		end := start
		for end < len(data) && data[end] >= 0x20 && data[end] <= 0x7e {
			end++
		}
		if end-start >= 4 {
			emit(start, "ascii", string(data[start:end]))
		}
		start = end + 1
	}
	for start := 0; start+1 < len(data); start += 2 {
		end := start
		var text []byte
		for end+1 < len(data) && data[end] >= 0x20 && data[end] <= 0x7e && data[end+1] == 0 {
			text = append(text, data[end])
			end += 2
		}
		if len(text) >= 4 {
			emit(start, "utf16", string(text))
			start = end - 2
		}
	}
}

func fileOffsetToRVA(image *pe.File, offset uint32) uint32 {
	for _, section := range image.Sections {
		if offset >= section.Offset && offset < section.Offset+section.Size {
			return section.VirtualAddress + offset - section.Offset
		}
	}
	return offset
}
