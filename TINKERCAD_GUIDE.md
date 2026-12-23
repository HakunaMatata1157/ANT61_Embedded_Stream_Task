# TinkerCAD Guide: Build, Load and Test

Follow the levels in order. Each one proves one more part of the system,
so if something fails you know which part to look at. Expected outputs come
from running the compiled sketch on two simulated Unos (`sim/transcript.txt`).
TinkerCAD should match them; the millisecond figures may differ slightly.

Record each result in the table in §6 and anything surprising in
`docs/DEV_LOG.md` (Hardware/simulation log).

---

## Level 0: PC tests (optional, no TinkerCAD)

These prove the calculator, protocol and retry logic on your PC.

**Windows (MSYS2 UCRT64 window):**
```
pacman -S --needed mingw-w64-ucrt-x86_64-gcc make     # once
cd /c/Users/Patil/MTRX2700/ANT61-Board-Calculator/tests
make NOSAN=1
```
Expected last lines: `eval 176 checks, 0 failures` … `misc 18 checks, 0
failures`, then `All host tests passed.`

**Check the sketch matches the sources** (Anaconda Prompt, in the repo folder):
```
python tools\build_sketch.py --check
```
Expected: `up to date: ANT61_Calculator.ino` and `up to date: ANT61_Calculator_compact.ino`.
If you edit anything in `src/` or `arduino/sketch_main.cpp`, run
`python tools\build_sketch.py` (no `--check`) to regenerate the sketch.

---

## Level 1: Build the circuit

1. Go to tinkercad.com → sign in → **Circuits** → **Create new Circuit**.
2. In the components panel (right), search **Arduino Uno R3** and drag **two**
   onto the canvas. Click each one and name them `A` and `B` in the
   inspector. The names are only for you.
3. Wires: click a pin, then click the other pin.
   * A **digital 3** → B **digital 2**
   * A **digital 2** → B **digital 3**
   * A **GND** → B **GND** (any GND pin on the board)

   TX goes to RX, so the two wires cross. The GND wire is required.
4. Optional, per board, but it makes the demo video clearer:
   * LED (green): anode (bent leg) → pin **5**; cathode → 220 Ω resistor → GND
   * LED (red): anode → pin **6**; cathode → 220 Ω resistor → GND
   * Pushbutton: one side → pin **4**, the opposite side → GND (no resistor
     needed: the sketch uses the internal pull-up)

---

## Level 2: Load the code

1. Click **Code** (top right), then change the dropdown from **Blocks** to
   **Text**. Accept the "blocks will be lost" message.
2. At the top of the code panel there is a device dropdown, e.g.
   `1 (Arduino Uno R3)`. Select **Arduino A**.
3. Open `arduino/ANT61_Calculator/ANT61_Calculator.ino` from the repo in a
   text editor (Notepad, VS Code), press Ctrl+A, then Ctrl+C.
4. In TinkerCAD's editor press Ctrl+A, Delete, Ctrl+V.
5. Select **Arduino B** in the dropdown and paste the **same** code again.

If TinkerCAD is slow with the 70 KB file, paste
`arduino/ANT61_Calculator_compact/ANT61_Calculator_compact.ino` instead. It
is the same code with the comments stripped, and it compiles to the
identical binary.

---

## Level 3: One board alive (link not used yet)

1. Click **Start Simulation**, then **Serial Monitor** (bottom of the code
   panel). The monitor shows the Arduino selected in the device dropdown.
2. Expected banner:
   ```
   ANT61 two-board calculator v2.0.0-arduino  (link: SoftwareSerial pins 2/3 @ 9600)
   Type an expression and press Send/Enter: the OTHER board evaluates it.
   ...
   >
   ```
3. Type in the box at the bottom of the monitor and click **Send**:

| Type | Expected |
|---|---|
| `:local -sqrt(2+4.25*8)` | `= -6.0   [local]` |
| `:local 1/0` | `error: division by zero at position 2`, the expression, and a `^` under `/` |
| `:help` | the command list |

If the compile fails: check that the whole file was pasted (the first line
starts with `/*` and the last line is `}`), and that the editor is in
**Text** mode.

---

## Level 4: The task (two boards)

With A selected in the dropdown:

| # | Do | Expected on A | Expected on B (select B in dropdown) |
|---|---|---|---|
| T1 | `-sqrt(2+4.25*8)` | `= -6.0   [seq 0, 1 attempt, … ms]`, green LED | `[peer asked] -sqrt(2+4.25*8)  = -6.0` |
| T2 | Press A's button | Same as T1 | Same as T1 |
| T3 | `(1+2)*3` | `= 9.0` | `[peer asked] (1+2)*3  = 9.0` |
| T4 | `1/(3-3)` | `error: division by zero at position 2` + caret, red LED | `-> error: division by zero` |
| T5 | `sqrt(-1)` | `error: math domain error at position 1` | |
| T6 | Select **B**, type `2*21` | (A shows `[peer asked] 2*21  = 42.0`) | `= 42.0`: either board can ask |
| T7 | `:ping` | `pong (… ms, 1 attempt)` | |
| T8 | `:selftest` | 19 lines `… PASS`, then `selftest: 19 passed, 0 failed -> PASS` | 19 `[peer asked]` lines |
| T9 | `:stats` | `errors crc 0 …  failed 0` | |
| T10 | `(((((((((((((((1)))))))))))))))` (15 pairs) | `= 1.0` (maximum nesting) | |
| T11 | 16 pairs of brackets | `error: expression nested too deeply` | |
| T12 | 61 characters, e.g. `1+1+…+1` with 31 ones | `error: expression longer than 60 characters` | |

**Film T1, T2, T6 and T8 for the video.** Use a screen recording of the
TinkerCAD window, switching the dropdown to show both monitors.

---

## Level 5: Reliability tests

TinkerCAD stops the simulation when you edit the circuit. For each test:
stop, change, start, test, then restore.

| # | Change | Do | Expected |
|---|---|---|---|
| R1 | Delete the A pin 3 → B pin 2 wire | `5*5` on A | After about 2 s (4 attempts × 500 ms): `error: no reply after 4 attempts … Check pin 3 -> pin 2 …`, red LED. The board does not hang |
| R2 | Put the wire back | `5*5` | `= 25.0` |
| R3 | Wire it wrongly: A pin 3 → B pin **3** | `5*5` | Clean timeout as R1, no garbage result |
| R4 | Remove the GND wire | `5*5` and `:stats` | Possibly still works: TinkerCAD may share ground between boards, which real boards on separate supplies do not. Note what you see; it's a good discussion point |
| R5 | On **B only**, change `#define LINK_BAUD 9600L` to `4800L` in the pasted code | `5*5` on A, then `:stats` on both | Timeouts, B's `crc`/`len`/`partial` counters rise, **no wrong results**. Change it back afterwards |
| R6 | Normal wiring, quick-fire: send `1+1`, then immediately `2+2` | | Second shows `busy: still waiting for the previous answer` or both succeed. Never a mixed-up answer |

R5 is the best demonstration that the CRC works: the bytes arrive corrupted,
and the system refuses to give a wrong answer.

---

## Level 6: Automated two-board simulation (optional, Linux/WSL)

This runs the compiled sketch on two simulated ATmega328P chips and repeats
Levels 3–5 automatically, including measuring the worst-case stack.

```
sudo apt install gcc-avr avr-libc arduino-core-avr arduino-mk arduino-builder \
                 arduino-ctags simavr libsimavr-dev libelf-dev
cd sim && make
```
Expected: `arduino-builder: … OK` twice, 23 `ok` lines, `sim: 23 checks, 0
failures`. The conversation of both boards is written to `sim/transcript.txt`.

---

## 6. Results table (fill in)

| Test | Result | Notes |
|---|---|---|
| Level 0 host tests | | |
| Level 3 banner / :local | | |
| T1–T12 | | |
| R1–R6 | | |
| Level 6 sim | | |

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| Compile error mentioning `SoftwareSerial` | Pasted only part of the file; the first `#include` lines are missing |
| Nothing in the Serial Monitor | Simulation not started, or the other Arduino is selected in the dropdown |
| Your typed text appears but nothing else happens for 2 s, then "no reply" | Wiring: TX/RX not crossed, wrong pins (must be 2 and 3), or B has no code |
| `[peer asked]` never appears on B | B's code missing, or the A pin 3 → B pin 2 wire is missing |
| Garbled characters in the monitor | Not expected (both console and code use 9600). Note it in DEV_LOG |
| `:stats` shows CRC errors on a normal circuit | TinkerCAD's SoftwareSerial timing; retries should still give correct answers. Record the counts: it's evidence the error handling works |
