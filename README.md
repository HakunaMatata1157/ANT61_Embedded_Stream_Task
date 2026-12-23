# ANT61 Embedded Stream Test Task: Two-Board Calculator

Two Arduino Uno boards exchange messages over a serial link. **Board A**
sends a numerical expression; **Board B** evaluates it and returns the
result. Built and demonstrated in **TinkerCAD Circuits**; the same sketch
runs unchanged on real Arduino Unos.

```
Board A input:  -sqrt(2+4.25*8)
Board B output: -6.0
```

Supported: `+ - * /`, `sqrt()` and round brackets (required by the brief),
plus `^` (power), `abs()`, unary signs and scientific notation (`1e3`). Errors
(division by zero, `sqrt(-1)`, bad syntax, …) are reported back with the
position of the problem.

| Document | Contents |
|---|---|
| [docs/TINKERCAD_GUIDE.md](docs/TINKERCAD_GUIDE.md) | **Step by step:** build the circuit, load the code, run every test |
| [docs/DESIGN.md](docs/DESIGN.md) | Architecture, protocol, **design decisions and the alternatives rejected** |
| [docs/TESTING.md](docs/TESTING.md) | How the solution was validated, with results |
| [docs/DEV_LOG.md](docs/DEV_LOG.md) | Iteration log: what changed, what broke, why |
| [docs/PRIOR_WORK.md](docs/PRIOR_WORK.md) | What was learned from earlier university work |
| [docs/LLM_USAGE.md](docs/LLM_USAGE.md) | Where and how an LLM was used |

---

## Circuit (TinkerCAD or real boards)

```
     Arduino A                         Arduino B
   +-----------+                     +-----------+
   |  pin 3 TX |-------------------->| pin 2 RX  |
   |  pin 2 RX |<--------------------| pin 3 TX  |
   |       GND |---------------------| GND       |
   +-----------+                     +-----------+
   Serial Monitor (USB, 9600 baud) on each board = the user console
```

Optional, on each board: green LED on pin 5 and red LED on pin 6 (each with a
220 Ω resistor to GND), and a push button from pin 4 to GND. The button sends
the brief's example. The built-in LED (pin 13) flashes on link activity.

**Both Arduinos run the same sketch.** Whichever one you type into acts as
Board A, and the other answers.

## Quick start in TinkerCAD

1. Build the circuit above (two *Arduino Uno R3*, three wires).
2. Open **Code → Text**, select each Arduino in turn, and paste the whole of
   [`arduino/ANT61_Calculator/ANT61_Calculator.ino`](arduino/ANT61_Calculator/ANT61_Calculator.ino)
   into it. If pasting is slow, use the identical code without comments in
   `arduino/ANT61_Calculator_compact/`.
3. **Start Simulation**, open the **Serial Monitor**, type `-sqrt(2+4.25*8)`
   and press **Send**:

```
-sqrt(2+4.25*8)
= -6.0   [seq 0, 1 attempt, 36 ms]
>
```

Full walkthrough and test plan: [docs/TINKERCAD_GUIDE.md](docs/TINKERCAD_GUIDE.md).

| Command | Action |
|---|---|
| `<expression>` | send to the other board and print its answer |
| `:local <expr>` | evaluate on this board only |
| `:ping` | check the link |
| `:selftest` | 19 test vectors through the link, PASS/FAIL each |
| `:stats` | frame, CRC, retry and timeout counters |

## How the code is organised

TinkerCAD accepts **one code file per Arduino**, but the code is developed
and tested as separate modules. `tools/build_sketch.py` merges them into
the single `.ino`, so the code that is tested is exactly the code that is
pasted.

```
src/                    portable C99 (also valid C++), no Arduino calls
  eval.c/.h             expression parser + evaluator (recursive descent)
  fmt.c/.h              float -> text, identical on PC and AVR
  proto.c/.h            frame encoder/decoder + CRC-16, resynchronises
  node.c/.h             request/response: sequence numbers, retries, reply cache
  console.c/.h          Serial Monitor line input (handles "no line ending")
arduino/
  sketch_main.cpp       Arduino layer: SoftwareSerial link, Serial console, LEDs, button
  ANT61_Calculator/ANT61_Calculator.ino                  GENERATED single-file sketch
  ANT61_Calculator_compact/ANT61_Calculator_compact.ino  same, without comments
tools/build_sketch.py   regenerates the .ino files (run after editing src/ or arduino/)
tests/                  PC unit tests, fault-injection link simulation, fuzzing
sim/                    the compiled sketch on two simulated ATmega328P chips (simavr)
tools/hil_test.py       automated test over USB for real Arduino boards
```

## Running the tests

```sh
cd tests && make          # Linux/WSL, with AddressSanitizer + UBSan
cd tests && make NOSAN=1  # Windows (MSYS2 UCRT64)
cd sim && make            # Linux/WSL: real Arduino build + two-Uno simulation
python tools/build_sketch.py --check   # the .ino files match the sources
```

Resource use on the Uno: **19.8 KB of 32 KB flash, 805 B of 2 KB RAM**, and
a measured worst-case stack of 922 B, leaving 320 B spare (see
[docs/TESTING.md](docs/TESTING.md)).
