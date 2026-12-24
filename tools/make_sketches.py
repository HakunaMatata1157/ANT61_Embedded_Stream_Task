"""Builds the single-file Arduino sketches.

TinkerCAD accepts one code file per board, so the modules in shared/ are pasted
into each sketch here instead of being copied by hand.

  python3 tools/make_sketches.py          write arduino/node_a and arduino/node_b
  python3 tools/make_sketches.py --check  fail if the sketches are out of date
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
STRUCT = re.compile(r"^typedef struct \{.*?^\} \w+;\n", re.S | re.M)


def header(name):
    text = (ROOT / "shared" / f"{name}.h").read_text(encoding="utf-8")
    text = re.sub(r"^#ifndef \w+_H\n#define \w+_H\n", "", text, flags=re.M)
    text = re.sub(r"\n#endif\s*$", "\n", text)
    return re.sub(r'^#include ".*"\n', "", text, flags=re.M)


def shared_block(modules):
    order = ["calc", "status_text", "frame", "requester", "responder", "blinker"]
    headers = [m for m in order if m in modules or f"{m}.h" in modules]
    sources = [m for m in order if m in modules]
    top, bottom = [], []
    for name in headers:
        top.append(f"/* ----- shared/{name}.h ----- */\n{header(name).strip()}\n")
    for name in sources:
        text = (ROOT / "shared" / f"{name}.c").read_text(encoding="utf-8")
        text = re.sub(r'^#include ".*"\n', "", text, flags=re.M)
        # The Arduino builder adds prototypes above the first function, so every
        # type has to be declared before then.
        for struct in STRUCT.findall(text):
            top.append(f"/* used by shared/{name}.c */\n{struct}")
            text = text.replace(struct, "")
        bottom.append(f"/* ----- shared/{name}.c ----- */\n{text.strip()}\n")
    note = ("/* Everything down to the \"sketch\" heading is generated from shared/ by\n"
            " * tools/make_sketches.py. Edit it there, not here. */\n")
    return "\n".join([note, *top, *bottom])


def build(name):
    text = (ROOT / "arduino" / "templates" / f"{name}.ino").read_text(encoding="utf-8")
    return re.sub(r"^//@SHARED (.*)$", lambda m: shared_block(m[1].split()).rstrip(), text, flags=re.M)


stale = []
for name in ("node_a", "node_b"):
    target = ROOT / "arduino" / name / f"{name}.ino"
    text = build(name)
    if "--check" in sys.argv:
        if not target.exists() or target.read_text(encoding="utf-8") != text:
            stale.append(name)
    else:
        target.parent.mkdir(exist_ok=True)
        target.write_text(text, encoding="utf-8", newline="\n")
        print("wrote", target.relative_to(ROOT))
if stale:
    sys.exit(f"Out of date: {', '.join(stale)}. Run: make sketches")
if "--check" in sys.argv:
    print("sketches match shared/")
