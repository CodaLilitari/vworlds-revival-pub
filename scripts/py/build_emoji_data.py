"""Writes content/Client-WV2/shared/emoji-data.js: the emoji that the modern client's picker offers.

Only needed when a new Unicode version brings new emoji. Their names are Emojibase's (MIT), which come from
Unicode's CLDR (Unicode License v3); both licenses are in content/Client-WV2/shared/emoji-license.txt.

    npm pack emojibase-data@18.0.0 && tar xzf emojibase-data-18.0.0.tgz
    python scripts/py/build_emoji_data.py package

The pictures are Windows' own (the Segoe UI Emoji font), so what isn't a picture there is left out: the flags
of countries, which Windows draws as two letters.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

GROUPS = ((0, "Smileys", "😀"), (1, "People", "👋"), (3, "Nature", "🐻"), (4, "Food", "🍎"), (5, "Travel", "🚗"),
          (6, "Activities", "⚽"), (7, "Objects", "💡"), (8, "Symbols", "❤️"), (9, "Flags", "🏁"))
TONES = "🏻🏼🏽🏾🏿"
SLOT = "\ufffc"             # where a skin tone goes
WORDS_IN = ("ru", "uk")     # besides English
OUT = Path(__file__).resolve().parents[2] / "content" / "Client-WV2" / "shared" / "emoji-data.js"


def tone_pattern(entry):
    """The emoji with SLOT wherever its skin tone goes, or "" if it has none (or needs one per person)."""
    toned = {s["tone"]: s["emoji"] for s in entry.get("skins", []) if isinstance(s["tone"], int)}
    if len(toned) != 5:
        return ""
    pattern = toned[1].replace(TONES[0], SLOT)
    same = all(pattern.replace(SLOT, TONES[tone - 1]) == toned[tone] for tone in toned)
    return pattern if same else ""


def words(entry, others):
    """What else it can be found by: its English tags, and its names and tags in the other languages."""
    found, seen = [], set(entry["label"].split())
    for source in [entry] + others:
        texts = list(source.get("tags", []))
        if source is not entry:
            texts.insert(0, source["label"])
        for text in texts:
            for word in str(text).lower().split():
                word = word.strip("«»“”\"',.:;()")
                if word and word not in seen:
                    seen.add(word)
                    found.append(word)
    return " ".join(found)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    data = Path(sys.argv[1])
    read = lambda lang: json.loads((data / lang / "data.json").read_text(encoding="utf-8"))
    other = [{e["hexcode"]: e for e in read(lang)} for lang in WORDS_IN]
    order = [g for g, _name, _icon in GROUPS]
    rows = []
    for entry in sorted(read("en"), key=lambda e: e.get("order") or 0):
        code_points = [int(c, 16) for c in entry["hexcode"].split("-")]
        country = any(0x1F1E6 <= c <= 0x1F1FF for c in code_points)
        region = code_points[-1] == 0xE007F                        # England, Scotland, Wales
        if entry.get("group") not in order or country or region:
            continue
        smiley = entry.get("emoticon") or ""
        rows.append([
            entry["emoji"], order.index(entry["group"]), entry["label"],
            words(entry, [o[entry["hexcode"]] for o in other if entry["hexcode"] in o]),
            smiley if isinstance(smiley, str) else smiley[0], tone_pattern(entry), entry["version"],
        ])
    lines = [
        "// Made by scripts/py/build_emoji_data.py from Emojibase; see emoji-license.txt. Don't edit it by hand.",
        "// Emoji, group, name, more words to find it by, smiley, the emoji with U+FFFC where a skin tone goes, and",
        "// the version of Unicode's emoji that it came with.",
        "export const EMOJI_GROUPS = " + json.dumps([[n, i] for _g, n, i in GROUPS], ensure_ascii=False) + ";",
        "export const EMOJI = [",
    ]
    lines += [json.dumps(r, ensure_ascii=False, separators=(",", ":")) + "," for r in rows]
    lines += ["];", ""]
    OUT.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"{OUT}: {len(rows)} emoji, {OUT.stat().st_size:,} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
