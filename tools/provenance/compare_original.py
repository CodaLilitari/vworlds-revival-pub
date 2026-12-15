#!/usr/bin/env python3
"""Compare this source tree with Microsoft's original Virtual Worlds 1.5 source release.

The original release is source.exe from vworlds.org (a self-extracting CAB). It holds
srczip.exe, a self-extracting zip of the source tree. Extract source.exe with 7-Zip or
cabextract, then point this script at srczip.exe or at a folder where srczip.exe has
been unpacked.

Every file of the original is put in one category:
  identical         same bytes
  line-endings      differs only in CRLF/LF
  whitespace        differs only in whitespace (including line endings)
  modified          real changes; lines added and removed are counted
  missing           not in this tree
Files in this tree that the original does not have are counted as added.

Paths are compared case-insensitively, as on Windows.
Uses the Python standard library only.

Usage:
  python3 tools/provenance/compare_original.py ORIGINAL [--tree .] [--details]
"""
import argparse
import collections
import difflib
import hashlib
import os
import sys
import zipfile

SKIP_DIRS = {".git", ".github", "build"}


def load_original(path):
    files = {}
    if os.path.isdir(path):
        for dp, dn, fn in os.walk(path):
            for f in fn:
                full = os.path.join(dp, f)
                rel = os.path.relpath(full, path).replace("\\", "/")
                with open(full, "rb") as fh:
                    files[rel.lower()] = (rel, fh.read())
    else:
        with zipfile.ZipFile(path) as z:  # zipfile reads self-extracting zips too
            for info in z.infolist():
                if info.is_dir():
                    continue
                rel = info.filename.replace("\\", "/")
                files[rel.lower()] = (rel, z.read(info))
    return files


def load_tree(root):
    files = {}
    for dp, dn, fn in os.walk(root):
        dn[:] = [d for d in dn if d not in SKIP_DIRS]
        for f in fn:
            full = os.path.join(dp, f)
            rel = os.path.relpath(full, root).replace("\\", "/")
            files[rel.lower()] = (rel, full)
    return files


def classify(a, b):
    if a == b:
        return "identical", 0, 0
    if a.replace(b"\r\n", b"\n") == b.replace(b"\r\n", b"\n"):
        return "line-endings", 0, 0
    if b"".join(a.split()) == b"".join(b.split()):
        return "whitespace", 0, 0
    la = a.replace(b"\r\n", b"\n").decode("latin-1").split("\n")
    lb = b.replace(b"\r\n", b"\n").decode("latin-1").split("\n")
    added = removed = 0
    for line in difflib.unified_diff(la, lb, lineterm="", n=0):
        if line.startswith("+") and not line.startswith("+++"):
            added += 1
        elif line.startswith("-") and not line.startswith("---"):
            removed += 1
    return "modified", added, removed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("original", help="srczip.exe from source.exe, or the folder it unpacks to")
    ap.add_argument("--tree", default=".", help="root of this source tree (default: .)")
    ap.add_argument("--details", action="store_true", help="list every modified and missing file")
    args = ap.parse_args()

    orig = load_original(args.original)
    tree = load_tree(args.tree)

    cats = collections.Counter()
    by_dir = collections.defaultdict(collections.Counter)
    modified, missing = [], []
    for key, (rel, data) in sorted(orig.items()):
        top = rel.split("/")[0] if "/" in rel else "(top level)"
        if key not in tree:
            cats["missing"] += 1
            by_dir[top]["missing"] += 1
            missing.append(rel)
            continue
        with open(tree[key][1], "rb") as fh:
            cat, add, rem = classify(data, fh.read())
        cats[cat] += 1
        by_dir[top][cat] += 1
        if cat == "modified":
            modified.append((rel, add, rem))
    added = sorted(rel for key, (rel, _) in tree.items() if key not in orig)
    added_by_dir = collections.Counter(r.split("/")[0] if "/" in r else "(top level)" for r in added)

    out = sys.stdout
    if not os.path.isdir(args.original):
        with open(args.original, "rb") as fh:
            out.write(f"Original: `{os.path.basename(args.original)}`, SHA-256 `{hashlib.sha256(fh.read()).hexdigest()}`\n\n")
    out.write(f"{len(orig)} files in the original, {len(tree)} in this tree.\n\n")
    out.write("| Category | Files |\n| --- | ---: |\n")
    for c in ["identical", "line-endings", "whitespace", "modified", "missing"]:
        out.write(f"| {c} | {cats[c]} |\n")
    out.write(f"| added (not in the original) | {len(added)} |\n\n")
    if modified:
        out.write(f"Modified files: {sum(a for _, a, _ in modified)} lines added and "
                  f"{sum(r for _, _, r in modified)} removed in total.\n\n")
    cols = ["identical", "line-endings", "whitespace", "modified", "missing"]
    out.write("| Folder | " + " | ".join(cols) + " | added |\n")
    out.write("| --- | " + " | ".join("---:" for _ in cols) + " | ---: |\n")
    for d in sorted(set(by_dir) | set(added_by_dir), key=str.lower):
        out.write(f"| `{d}` | " + " | ".join(str(by_dir[d][c]) for c in cols) + f" | {added_by_dir[d]} |\n")
    out.write("\n")
    if missing:
        out.write("Missing from this tree:\n\n" + "".join(f"- `{m}`\n" for m in missing) + "\n")
    if args.details and modified:
        out.write("Modified files (lines added / removed):\n\n")
        for rel, a, r in sorted(modified, key=lambda x: -(x[1] + x[2])):
            out.write(f"- `{rel}`: +{a} / -{r}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
