#!/usr/bin/env python3
"""How much of our own code the tests go through.

  tests/coverage.py BUILD_DIR [--min 85] [--missing FILE]

Counts the lines of every file in src/. Files that this build can't compile, such as the Objective-C
part of macOS, count as well: as not tested. Libraries are left out. Needs only gcov, which comes with GCC.
"""
import argparse
import json
import pathlib
import re
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
args = argparse.ArgumentParser()
args.add_argument("build", type=pathlib.Path)
args.add_argument("--min", type=float, default=0)
args.add_argument("--missing", default="", help="show the untested lines of files with this in their name")
args = args.parse_args()

lines = {}  # file: {line: times}
for notes in args.build.resolve().rglob("*.gcno"):
    out = subprocess.run(["gcov", "--json-format", "--stdout", notes], cwd=args.build, capture_output=True, text=True).stdout
    for doc in out.splitlines():
        for f in json.loads(doc)["files"] if doc.startswith("{") else []:
            path = (args.build / f["file"]).resolve()
            if (root / "src") not in path.parents:
                continue
            seen = lines.setdefault(path.relative_to(root).as_posix(), {})
            for l in f["lines"]:
                seen[l["line_number"]] = max(seen.get(l["line_number"], 0), l["count"])

for path in (root / "src").rglob("*"):
    name = path.relative_to(root).as_posix()
    if path.suffix in (".cpp", ".mm", ".c") and name not in lines:
        # Not compiled here: every line with something to do counts as not tested.
        code = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(), flags=re.S).split("\n")
        todo = {n: 0 for n, l in enumerate(code, 1) if re.search(r"\w.*[;{]", l) and not re.match(r"\s*(#|using|namespace|struct|extern|static const)", l)}
        if todo:
            lines[name] = todo

total = hit = 0
for name, l in sorted(lines.items()):
    if not l:
        continue
    done = sum(1 for c in l.values() if c)
    total, hit = total + len(l), hit + done
    print(f"{100 * done / len(l):6.1f}%  {done:5} of {len(l):5}  {name}")
    if args.missing and args.missing in name:
        text = (root / name).read_text().split("\n")
        for n in sorted(n for n, c in l.items() if not c):
            print(f"          {n:5}  {text[n - 1].strip()[:150]}")
percent = 100 * hit / total if total else 0
print(f"{percent:6.1f}%  {hit:5} of {total:5}  all of src/")
if percent < args.min:
    sys.exit(f"Too little is tested: {percent:.1f}%, at least {args.min:g}% is needed.")
