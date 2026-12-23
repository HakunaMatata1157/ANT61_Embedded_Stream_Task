#!/usr/bin/env python3
"""
Build the single-file Arduino sketch from the modular sources.

TinkerCAD Circuits accepts exactly one code file per Arduino, but the code
is developed and unit-tested as separate modules in src/. This script
concatenates ("amalgamates") them, in dependency order, into

    arduino/ANT61_Calculator/ANT61_Calculator.ino

so there is one source of truth: never edit the .ino by hand. A second,
comment-free copy (same code, ~35 % smaller, easier to paste) is written to

    arduino/ANT61_Calculator_compact/ANT61_Calculator_compact.ino

    python tools/build_sketch.py            # write both sketches
    python tools/build_sketch.py --check    # fail if either is out of date
    python tools/build_sketch.py --compact -o FILE   # one custom output

Checks done while building:
  * every local #include "x.h" is resolved and removed
  * static function names must be unique across modules (they all end up
    in one translation unit, where duplicates would not compile)

Why types are "hoisted": the Arduino IDE and TinkerCAD automatically
insert a prototype for every function just before the FIRST function in
the sketch. A prototype that mentions a type declared later (e.g. eval.c's
private parser_t) then fails with "'parse_term' cannot be used as a
function". So every block marked  /* @hoist-begin */ ... /* @hoist-end */
in src/*.c is moved up, above all functions. (Found by compiling with the
real arduino-builder; see docs/DEV_LOG.md.)
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
HEADERS = ["eval.h", "fmt.h", "proto.h", "node.h", "console.h"]   # dependency order
SOURCES = ["eval.c", "fmt.c", "proto.c", "node.c", "console.c"]
APP = ROOT / "arduino" / "sketch_main.cpp"
OUT = ROOT / "arduino" / "ANT61_Calculator" / "ANT61_Calculator.ino"
OUT_COMPACT = ROOT / "arduino" / "ANT61_Calculator_compact" / "ANT61_Calculator_compact.ino"

HOIST = re.compile(r'/\* @hoist-begin[^*]*\*/\n(.*?)\n/\* @hoist-end \*/', re.S)
LOCAL_INC = re.compile(r'^\s*#\s*include\s+"([^"]+)"\s*$', re.M)
SYS_INC = re.compile(r'^\s*#\s*include\s+<([^>]+)>\s*$', re.M)
STATIC_FN = re.compile(r'^static\s+(?:inline\s+)?[\w\s\*]+?\b(\w+)\s*\([^;]*$', re.M)


def strip_comments(code):
    """Remove // and /* */ comments, respecting string and char literals
    (e.g. the "+-*/^" string in eval.c must survive)."""
    out, i, n = [], 0, len(code)
    while i < n:
        c = code[i]
        if c in "\"'":
            q, j = c, i + 1
            while j < n and code[j] != q:
                j += 2 if code[j] == "\\" else 1
            out.append(code[i:j + 1])
            i = j + 1
        elif code.startswith("//", i):
            while i < n and code[i] != "\n":
                i += 1
        elif code.startswith("/*", i):
            j = code.find("*/", i + 2)
            nl = code.count("\n", i, j)
            out.append("\n" * min(nl, 1))
            i = j + 2
        else:
            out.append(c)
            i += 1
    text = "".join(out)
    text = re.sub(r"[ \t]+\n", "\n", text)
    return re.sub(r"\n{3,}", "\n\n", text)


def build(compact):
    parts, sys_includes, statics, hoisted = [], [], {}, []
    known = set(HEADERS)

    def take(path):
        code = path.read_text()
        for inc in LOCAL_INC.findall(code):
            if inc not in known:
                sys.exit(f"{path.name}: unknown local include \"{inc}\"")
        code = LOCAL_INC.sub("", code)
        for inc in SYS_INC.findall(code):
            if inc not in sys_includes:
                sys_includes.append(inc)
        code = SYS_INC.sub("", code)
        for block in HOIST.findall(code):
            hoisted.append(f"/* from {path.name} */\n{block.strip()}\n")
        code = HOIST.sub("/* (private types moved to the top of the sketch) */", code)
        for name in STATIC_FN.findall(code):
            if name in statics and statics[name] != path.name:
                sys.exit(f"duplicate static function '{name}' in {statics[name]} and {path.name}")
            statics[name] = path.name
        if compact:
            code = strip_comments(code)
        rel = path.relative_to(ROOT).as_posix()
        return f"\n/* ===== {rel} ===== */\n{code.strip()}\n"

    for h in HEADERS:
        parts.append(take(SRC / h))
    sources = [take(SRC / c) for c in SOURCES] + [take(APP)]
    parts.append("\n/* ===== private types of the modules below (hoisted) ===== */\n"
                 + "\n".join(hoisted))
    parts.extend(sources)

    # Library includes first, so the Arduino builder finds them.
    sys_includes.sort(key=lambda s: (s != "SoftwareSerial.h", s))
    head = (
        "/*\n"
        " * ANT61 two-board calculator -- single-file Arduino sketch.\n"
        " *\n"
        " * GENERATED FILE: do not edit. Edit the files in src/ or arduino/sketch_main.cpp,\n"
        " * then run:  python tools/build_sketch.py\n"
        " *\n"
        " * Paste this whole file into the Code panel (Text mode) of BOTH Arduinos\n"
        " * in TinkerCAD, or open it in the Arduino IDE for a real Uno.\n"
        " */\n"
        + "".join(f"#include <{i}>\n" for i in sys_includes)
    )
    return head + "".join(parts)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--compact", action="store_true", help="strip comments (with -o)")
    ap.add_argument("--check", action="store_true", help="verify the sketches are up to date")
    ap.add_argument("-o", "--output", type=pathlib.Path, help="write one sketch to this file")
    args = ap.parse_args()

    if args.output:
        targets = [(args.output, args.compact)]
    else:
        targets = [(OUT, False), (OUT_COMPACT, True)]

    for out, compact in targets:
        text = build(compact)
        if args.check:
            if not out.exists() or out.read_text() != text:
                sys.exit(f"{out} is out of date: run python tools/build_sketch.py")
            print(f"up to date: {out.name}")
            continue
        out.parent.mkdir(parents=True, exist_ok=True)
        with open(out, "w", newline="\n") as f:
            f.write(text)
        print(f"wrote {out}  ({len(text.splitlines())} lines, {len(text)} bytes)")


if __name__ == "__main__":
    main()
