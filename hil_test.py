#!/usr/bin/env python3
"""
Hardware-in-the-loop test for the two-board calculator, for REAL Arduino
Unos. (TinkerCAD has no COM port, so there use :selftest instead, and
sim/ for an automated two-board run.)

Connect both boards (pin 3 -> pin 2 both ways, + GND), plug Board A's USB
into the PC, close the Arduino IDE Serial Monitor, then run:

    pip install pyserial
    python tools/hil_test.py COM5            (Windows)
    python tools/hil_test.py /dev/ttyACM0    (Linux / macOS)

The script types expressions into Board A's console, exactly like a person
would. Board A sends them to Board B over the SoftwareSerial link, and the printed
answers are checked against an independent reference: Python's own
double-precision arithmetic. Results are written to hil_results.csv.
Opening the port resets an Uno, so the script waits for the banner first.

Options:
    --random N    also run N randomly generated expressions (default 200)
    --seed S      random seed (default 1), so a failing run can be repeated
"""
import argparse
import csv
import math
import random
import re
import sys
import time

try:
    import serial  # pyserial
except ImportError:
    sys.exit("pyserial is not installed: run  pip install pyserial")

PROMPT = b"> "
REL_TOL = 2e-5  # the board prints 6 significant digits (src/fmt.h)
MAX_LEN = 60    # EVAL_MAX_EXPR_LEN in src/eval.h

# (expression, expected) where expected is a number or an error prefix
FIXED = [
    ("-sqrt(2+4.25*8)", -6.0),          # the example from the brief
    ("1+2*3", 7.0), ("(1+2)*3", 9.0), ("10-4-3", 3.0), ("7/2", 3.5),
    ("sqrt(16)", 4.0), ("-2^2", -4.0), ("2^3^2", 512.0), ("abs(-2.5)", 2.5),
    ("  1 + 2 ", 3.0), ("1e3/8", 125.0), ("((((((1))))))", 1.0),
    ("1/0", "error: division by zero"),
    ("sqrt(-1)", "error: math domain error"),
    ("(1+2", "error: mismatched bracket"),
    ("1+", "error: syntax error"),
    ("2$", "error: invalid character"),
    ("foo(1)", "error: unknown function"),
]


def reference(expr):
    """Evaluate with Python as an independent reference (double precision)."""
    py = expr.replace("^", "**")
    try:
        return float(eval(py, {"__builtins__": {}}, {"sqrt": math.sqrt, "abs": abs}))
    except ZeroDivisionError:
        return "error: division by zero"
    except ValueError:
        return "error: math domain error"


def random_expr(rng, depth=3):
    if depth == 0 or rng.random() < 0.3:
        whole = rng.randint(0, 99)
        return str(whole) if rng.random() < 0.5 else f"{whole}.{rng.choice(['25', '5', '75'])}"
    a, b = random_expr(rng, depth - 1), random_expr(rng, depth - 1)
    form = rng.choice(["({}+{})", "({}-{})", "{}*{}", "{}/{}", "sqrt(abs({}))", "-({})"])
    if form == "{}/{}":
        return f"{a}/{rng.randint(1, 9)}"
    if "{}" in form and form.count("{}") == 1:
        return form.format(a)
    return form.format(a, b)


class Board:
    def __init__(self, port):
        self.ser = serial.Serial(port, 9600, timeout=0.1)
        self.read_until_prompt(4.0)      # Uno resets on open: wait for banner
        self.ser.reset_input_buffer()
        self.ser.write(b"\n")
        self.read_until_prompt(2.0)

    def read_until_prompt(self, timeout):
        data = b""
        end = time.time() + timeout
        while time.time() < end:
            data += self.ser.read(256)
            if data.endswith(PROMPT):
                return data.decode(errors="replace")
        raise TimeoutError(f"no prompt from board; got {data!r}")

    def ask(self, expr):
        t0 = time.time()
        self.ser.write(expr.encode() + b"\n")
        out = self.read_until_prompt(8.0)
        dt = (time.time() - t0) * 1000
        for line in out.splitlines():
            line = line.strip()
            if line.startswith("= "):
                m = re.match(r"=\s+(\S+)", line)
                return float(m.group(1)), line, dt
            if line.startswith("error:"):
                return line, line, dt
        return None, out, dt


def check(expected, got):
    if isinstance(expected, str):
        return isinstance(got, str) and got.startswith(expected)
    if isinstance(got, float):
        return math.isclose(got, expected, rel_tol=REL_TOL, abs_tol=1e-6)
    # float32 overflow where double does not overflow is acceptable
    return isinstance(got, str) and "out of range" in got and abs(expected) > 3.4e38


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("--random", type=int, default=200)
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    rng = random.Random(args.seed)
    cases = list(FIXED)
    for _ in range(args.random):
        e = random_expr(rng)
        if len(e) <= MAX_LEN:
            cases.append((e, reference(e)))

    board = Board(args.port)
    passed = failed = 0
    with open("hil_results.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["expression", "expected", "board_output", "ms", "result"])
        for expr, want in cases:
            got, raw, ms = board.ask(expr)
            ok = check(want, got)
            passed += ok
            failed += not ok
            w.writerow([expr, want, raw, f"{ms:.0f}", "PASS" if ok else "FAIL"])
            if not ok:
                print(f"FAIL  {expr!r}: expected {want!r}, board said {raw!r}")
    print(f"{passed} passed, {failed} failed  (details in hil_results.csv)")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
