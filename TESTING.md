# Testing and Validation

The brief asks *"How have you validated the functionality and reliability of
your solution?"* Testing is layered so each kind of fault is caught as
cheaply as possible, before anything runs in TinkerCAD.

| Level | What | Where | Needs |
|---|---|---|---|
| 1 | Unit tests of each module | `tests/test_*.c` | PC |
| 2 | Randomised, differential and fuzz tests | same | PC |
| 3 | Two complete nodes over a simulated faulty link | `tests/test_link.c` | PC |
| 4 | Static checks: `-Wall -Wextra -Wconversion -Werror`, AddressSanitizer, UBSan; Windows (MinGW) build | `tests/Makefile` | PC |
| 5 | Sketch compiled by **arduino-builder** (the Arduino IDE's builder, including its prototype generation, as TinkerCAD does) | `sim/Makefile` (`ide`) | Linux/WSL |
| 6 | **Compiled sketch on two simulated ATmega328P chips**, wired like the circuit; measures true peak stack | `sim/two_uno.c` | Linux/WSL |
| 7 | On-target self test through the link | `:selftest` | TinkerCAD |
| 8 | Manual functional and fault tests | `docs/TINKERCAD_GUIDE.md` | TinkerCAD |
| 9 | Automated USB test against Python's arithmetic | `tools/hil_test.py` | real Unos (optional) |

## 1. Host test results

`cd tests && make` (gcc 13, `-fsanitize=address,undefined`):

```
  random: 39945 expressions compared with double precision
eval         176 checks, 0 failures
  fmt: 196033 random floats: 98.990% exactly rounded overall, 90730 of 90730 in 1e-11..1e24 exactly rounded, 0 off by >1 digit
fmt          61 checks, 0 failures
  fuzz: 1 accidental frames, 256747 rejected
proto        284 checks, 0 failures
  drop 0.001 flip 0.001 insert 0.000: model 100.0%, 3000/3000 ok, 0 timeouts, ... wrong 0
  drop 0.005 flip 0.005 insert 0.002: model 98.5%, 2961/3000 ok, 39 timeouts, ... wrong 0
  drop 0.020 flip 0.020 insert 0.010: model 67.5%, 2078/3000 ok, 922 timeouts, ... wrong 0
  drop 0.000 flip 0.050 insert 0.000: model 67.5%, 2028/3000 ok, 972 timeouts, ... wrong 0
link         12078 checks, 0 failures
misc         18 checks, 0 failures
All host tests passed.
```

The same five programs also compile warning-free with the Windows MinGW-w64
compiler (`make NOSAN=1 CC=x86_64-w64-mingw32-gcc`).

## 2. What each host test proves

**`test_eval.c`: evaluator**
* 43 valid expressions: the brief's example, every operator, precedence,
  associativity (`10-4-3`, `2^3^2`), unary signs (`--3`, `3*-2`), number formats
  (`.5`, `5.`, `1e3`), whitespace, upper case, nesting.
* 30 invalid expressions: each error code **and its exact position**.
* Limits: 15 nested brackets accepted, 16 rejected (also 40 unary minuses, 25
  chained `^`); 60 characters accepted, 61 rejected; input that is not
  NUL-terminated is read only up to its length.
* Error text: every code has text that fits `EVAL_STATUS_TEXT_MAX`, and
  truncation is safe.
* **Differential:** ~40,000 random expressions (≤ 60 chars) are evaluated by
  the firmware in float and by the generator in double; they must agree
  within 2·10⁻⁵.
* **Fuzz:** 300,000 random strings never crash, never trip ASan/UBSan, and
  always return an in-range status.

**`test_fmt.c`: number output**
* 25 fixed cases: `-6.0`, `0.333333`, carries (`1.99999988 → 2.0`,
  `9.9999995 → 10.0`), and the switch to scientific notation (`1.23457e+06`).
* NaN/inf, a too-small buffer, a NULL buffer.
* **Accuracy against exact rounding** over 196,000 random floats: the last
  digit is never more than 1 off, and is **always exact from 1e-11 to 1e24**
  (90,730 of 90,730), covering everything the calculator will realistically
  print.

**`test_proto.c`: framing**
* CRC check value `"123456789" → 0x29B1` (the published reference value).
* Round trip for every payload length 0…64.
* A payload made only of the bytes that break simpler designs (`0x02`,
  `0x0A`, `0x00`, `0xFF`, `0x03`).
* **Every single-bit error, and every 2-bit error within 16 bits,** is rejected.
* Resync after garbage, after a fake SOF whose LEN covers a real frame, after
  an oversized LEN, and after a truncated frame.
* 2,000,000 random bytes: no crash; accidental valid frames as rare as
  CRC-16 predicts.

**`test_link.c`: whole system without hardware.** Two complete nodes (real
`node.c`, `proto.c`, `eval.c`) connected by a simulated 9600-baud link that
drops, flips and inserts bytes, with a simulated clock.
* Clean link: first-attempt success, correct results.
* Both boards requesting at once; ping; busy and argument handling.
* Dead link: exactly one timeout after 4 attempts.
* Lost reply: B evaluates **once**, and A's retry is served from B's cache.
* **Noise sweep (12,000 requests):** **exactly one reply per request and never
  a wrong result.** The success rate matches an independent probability
  model at every noise level, which shows retries are not wasted.

**`test_misc.c`: console input:** CR, LF, CRLF and **no line ending**
(TinkerCAD) via the idle timeout, `millis()` wrap-around, backspace, Ctrl-C,
overlong lines.

## 3. Arduino build and two-Uno simulation (`cd sim && make`)

```
arduino-builder: ANT61_Calculator.ino OK -- Sketch uses 19756 bytes, Global variables use 805 bytes
arduino-builder: ANT61_Calculator_compact.ino OK -- Sketch uses 19756 bytes, Global variables use 805 bytes
Two simulated Arduino Unos (ATmega328P @ 16 MHz), same sketch on both
  ok   A boots and prints banner
  ok   brief example, no line ending           board A: "= -6.0"
  ok     ... B evaluated it                    board B: "[peer asked] -sqrt(2+4.25*8)  = -6.0"
  ok   newline-terminated input                board A: "= 9.0"
  ok   division by zero                        board A: "error: division by zero at position 2"
  ok   B as requester                          board B: "= 42.0"
  ok   15 nested brackets over the link        board A: "= 1.0"
  ok   16 nested brackets rejected             board A: "nested too deeply"
  ok   on-target self test (19 vectors)        board A: "selftest: 19 passed, 0 failed -> PASS"
  ok   no CRC errors on a clean link           board A: "errors crc 0"
  ok   link cut -> clean timeout               board A: "error: no reply after 4 attempts"
  ok   link restored -> works again            board A: "= 25.0"
  ...
RAM: static data ends at 0x0425. Lowest stack pointer: A 0x0706, B 0x0565
     => peak stack use A 505 bytes, B 922 bytes; free at worst A 737, B 320 bytes
sim: 23 checks, 0 failures
```

**Why this matters:** it runs the **actual machine code** the Uno executes:
the Arduino core, SoftwareSerial's bit-timing and pin-change interrupts,
`millis()`, and avr-libc's software float, with two chips wired pin to pin.
The **peak stack** is measured by watching the stack pointer on every
instruction, not estimated. Board B peaks at 922 B while serving the deepest
allowed expression, leaving 320 B of the 2 KB free.

`sim/transcript.txt` shows both Serial Monitors as the boards talk, and is
what TinkerCAD should show.

## 4. In TinkerCAD

Procedure and results table: `docs/TINKERCAD_GUIDE.md` (T1–T12 functional,
R1–R6 fault tests, including corrupting the link with a baud-rate mismatch).
`:selftest` sends 19 expressions over the real simulated link, compares each
reply with a local evaluation (both boards run identical code, so they must
match bit for bit), and prints PASS/FAIL.
