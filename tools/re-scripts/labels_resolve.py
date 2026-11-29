"""Resolve scanned label entries to text and build vehicle display names."""
import collections
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
from wallet_probe import Proc  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
TEXT_VT = 0x06501A20


def main():
    p = Proc()
    texts = collections.defaultdict(collections.Counter)
    vts = collections.Counter()
    for line in open(os.path.join(HERE, "label_entries.txt"), encoding="utf-8-sig", errors="replace"):
        parts = line.split()
        if len(parts) != 3:
            continue
        h, ptr = int(parts[0], 16), int(parts[1], 16)
        vt = p.u64(ptr)
        if vt is None:
            continue
        vts[vt - p.base] += 1
        if vt != p.base + TEXT_VT:
            continue
        tp = p.u64(ptr + 8)
        raw = p.read(tp, 160) if tp else None
        if not raw:
            continue
        s = raw.split(b"\0")[0]
        try:
            text = s.decode("utf-8")
        except UnicodeDecodeError:
            continue
        if text and len(text) < 64:
            texts[h][text] += 1
    print("value vtables seen:", [(f"image+{k:X}", n) for k, n in vts.most_common(5)])
    labels = {h: c.most_common(1)[0][0] for h, c in texts.items()}
    models = json.load(open(os.path.join(HERE, "vehicle_models.json")))
    named = 0
    for m in models:
        name = labels.get(m["name_hash"])
        maker = labels.get(m["maker_hash"])
        m["name"] = name
        m["maker"] = maker
        named += name is not None
    json.dump(models, open(os.path.join(HERE, "vehicle_models_named.json"), "w", encoding="utf-8"),
              indent=1, ensure_ascii=False)
    print(f"{len(labels)} labels resolved; {named}/{len(models)} models named")
    for m in sorted(models, key=lambda m: (m["name"] is None, m["type"], m["index"]))[:60]:
        print(f"  {m['index']:6d} type {m['type']:2d} {m['dims']}  {m['maker']!s:18} {m['name']}")


if __name__ == "__main__":
    main()
