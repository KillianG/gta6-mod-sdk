"""Generate examples/cheat_menu/vehicle_names.h from the resolved vehicle labels."""
import json
import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1]


def ascii_text(s):
    s = unicodedata.normalize("NFKD", s)
    s = "".join(c for c in s if not unicodedata.combining(c))
    return s.encode("ascii", "replace").decode().replace("\\", "/").replace('"', "'")


def main():
    models = json.load(open(os.path.join(HERE, "vehicle_models_named.json"), encoding="utf-8"))
    names = {}
    for m in models:
        if not m.get("name"):
            continue
        text = f"{m['maker']} {m['name']}" if m.get("maker") else m["name"]
        names[m["name_hash"]] = ascii_text(text)
    lines = [
        "// Generated from the title's own text tables (build 6AF783D4, French locale) by gen_names.py.",
        "// Key: vehicle model info +0x118 (joaat of the model name). Value: maker + display name.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "struct vehicle_name {",
        "    uint32_t hash;",
        "    const char* text;",
        "};",
        "",
        "// Sorted by hash for binary search.",
        "inline constexpr vehicle_name vehicle_names[] = {",
    ]
    for h in sorted(names):
        lines.append(f'    {{0x{h:08X}u, "{names[h]}"}},')
    lines += ["};", ""]
    with open(OUT, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"wrote {len(names)} names to {OUT}")


if __name__ == "__main__":
    main()
