# Development Log

The brief asks for "a log of your iterations". Each entry: what was tried,
what happened, what changed. Newest at the bottom. Entries 1–12 cover the
development sessions with an LLM assistant (see `LLM_USAGE.md`).
Iterations 1–7 targeted an STM32F3; iteration 8 moved to Arduino Uno /
TinkerCAD. TinkerCAD entries follow at the end.

---

### Iteration 0: Understand the task and existing work (21 Dec 2026)
* Read the brief. The core is two parts: (1) reliable board-to-board
  messaging, and (2) an expression evaluator. The emphasis is on process,
  validation and alternatives.
* Reviewed my MTRX2700 repos (assembly lab and C lab). Useful: the framing,
  ACK/NAK and timeout ideas, plus experience with UART on the F3 Discovery.
  Problems found in that code that I don't want to repeat are listed in
  `PRIOR_WORK.md` (newline-terminated binary frames, silent TX drops, no
  checksum in the integration task).
* Decision: write new, portable modules instead of adapting the group code,
  so every module can be unit tested on a PC before hardware is involved.

### Iteration 1: Evaluator first, tested on the PC
* Wrote `eval.c` as a recursive-descent parser (DESIGN D5; shunting-yard
  considered and rejected).
* Added a depth limit immediately: a recursive parser on a microcontroller with
  a 1 KB default stack is a crash waiting for input like `((((((…`.
* **Result:** 170 checks passed on the first build, including 20,000 random
  expressions compared against a double-precision reference.

### Iteration 2: Float formatting (the `%f` trap)
* `printf("%f")` prints nothing with newlib-nano unless the project links
  `-u _printf_float` (about 10 kB). Wrote `fmt_real()` instead (DESIGN D10).
* **Problem:** 2 test failures. Investigation: the *tests* were wrong, not the
  formatter. `1e-38f` is really stored as `9.99999935e-39`, so the correct
  7-digit output is `9.999999e-39`. `99999.995f` is stored as `99999.9922`.
  Fixed the expectations and added a comment on each, then picked
  `1.99999988f` (the float just below 2) as the real carry-rounding test.
  Lesson: write float test values from what the type can actually hold.

### Iteration 3: Framing and CRC
* Length-delimited frame with SOF and CRC-16 (DESIGN D2/D3).
* Decoder rescans a rejected frame for the next SOF: found while designing a
  test where line noise contains a stray `0x02` whose fake LEN covers a
  real frame. Without the rescan, that real frame would be lost.
* Build with `-Wconversion -Werror` caught an implicit int→uint16 narrowing in
  the CRC loop. Rewritten with explicit casts.
* **Result:** every single-bit and 2-bit error detected. Fuzz: 1 accidental
  frame in 2M random bytes, consistent with 1/65536.

### Iteration 4: Request/response layer and the fault-injection simulation
* `node.c`: sequence numbers, 300 ms timeout, 4 attempts, reply cache.
* Built `test_link.c`: two nodes connected by a simulated link that drops,
  flips and inserts bytes.
* **Problem 1:** far more timeouts than expected. At 0.1 % byte loss, 2 of
  2000 requests failed, where probability predicts about 0.03. Cause: on a
  CRC error while waiting, the node retried *immediately*, and one corrupted
  reply can produce several decode errors (the rescan finds more SOF bytes in
  the garbage), so a single noise burst burned all 4 attempts in a few
  milliseconds.
  **Fix:** a decode error or NAK now only brings the next retry forward
  (to 25 ms), at most once per attempt.
* **Problem 2:** my test thresholds (e.g. "90 % success at 5 % byte errors")
  were guesses. Replaced them with a probability model of the link. After the
  fix, measured success matches the model at every noise level (e.g. 98.2 %
  predicted, 98.4 % measured). Most importantly: **0 wrong results and exactly
  one reply per request** in all 12,000 simulated requests.
* **Problem 3:** the "lost reply" test passed for the wrong reason. In the
  simulator, B's reply reached A in the same simulated millisecond, before
  the test discarded it. Rewrote the test to deliver the request by hand and
  drop the reply in between.

### Iteration 5: STM32 layer
* UART4 (PC10/PC11) for the link, USART1 (ST-LINK VCP) for the console
  (DESIGN D1). Interrupt RX/TX with ring buffers (D9).
* **FPU:** compiled with `-mfloat-abi=hard`, but the FPU is off at reset.
  Executing a float instruction first would cause a UsageFault. The ST startup
  file calls `SystemInit()` but only declares it weak (no definition in the
  project), so I defined `SystemInit()` to switch the FPU on before `main`.
* Checked the disassembly: `sqrtf` compiles to one `vsqrt.f32` instruction
  (with `-fno-math-errno`).
* `-fstack-usage`: 88 bytes per nesting level, so about 3 KB at the depth
  limit. Raised the linker's stack reservation from 1 KB to 4 KB.
* Build: 35 KB flash, 8.9 KB RAM.

### Iteration 6: Same firmware on both boards
* Made every board both requester and responder (DESIGN D8). Removes the
  "flashed the wrong build" failure mode and allows one-board loopback testing.

### Iteration 7: Make the host tests build on Windows (22 Dec 2026)
* Before running the tests on my Windows PC, cross-compiled them with the
  MinGW-w64 Windows compiler. **Build failed:** the test random number
  generators used `unsigned long` with 64-bit constants. `unsigned long` is
  64 bits on Linux but **32 bits on Windows**, so the multiply was truncated
  and `>> 33` shifted by more than the width of the type.
* Fix: use `uint64_t` (fixed width) everywhere in the tests. Also gave a test
  buffer an initial value after a MinGW-only "maybe uninitialised" warning.
* Lesson: never assume the size of `int`/`long`. The firmware itself already
  used `<stdint.h>` types; the tests didn't.
* Result: all five tests compile cleanly with `x86_64-w64-mingw32-gcc -Werror`;
  Linux run with sanitizers still 0 failures.

### Iteration 8: Platform change, STM32F3 → Arduino Uno in TinkerCAD (22 Dec 2026)
* I don't have two STM32 boards, so the target became two Arduino Unos in
  TinkerCAD (DESIGN D0). New constraints: 2 KB RAM (was 40 KB), no FPU and no
  `double`, 16-bit `int`, one code file per board.
* **Payoff of the earlier design:** `eval`, `fmt`, `proto`, `node` and
  `console` had no hardware calls, so they moved to `src/` almost unchanged
  and their 12,000+ host tests still applied. Only the glue was rewritten:
  `arduino/sketch_main.cpp` (SoftwareSerial, Serial Monitor, LEDs, button),
  about 400 lines.
* Link: SoftwareSerial on pins 2/3 at 9600, keeping the hardware UART for the
  Serial Monitor. Considered: hardware Serial (shared with the monitor),
  and I²C (master/slave, kept as a fallback). DESIGN D1.
* Sized for 2 KB: 60-character expressions, 64-byte payloads, nesting 16, all
  strings in flash (`F()`, `PROGMEM`), error text stored in flash too.
* Timeouts rescaled for 9600 baud: 500 ms per attempt, 30 ms inter-byte.
* TinkerCAD's Serial Monitor sends **no line ending**, so the console now also
  ends a line after 150 ms of silence (DESIGN D11). New tests for it.
* SoftwareSerial is half-duplex, so the one-board loopback test from the STM32
  version is impossible. Replaced by a two-board simulator (iteration 12).

### Iteration 9: 16-bit `int` and AVR libraries
* `(raw[i] << 8)` in the CRC check: on AVR a `uint8_t` promotes to a 16-bit
  signed `int`, so `0xFF << 8` overflows, which is undefined behaviour. Cast
  to `uint16_t` before shifting.
* avr-libc does not reliably provide `sqrtf`, `powf` or `isfinite`; used the
  `double` names (which are float on AVR) behind macros, plus a portable
  `is_finite()` (`v - v == 0`).
* First compile for the Uno (Arduino core 1.8 via Arduino-Makefile): built
  first time. 20.4 KB flash, 925 B RAM.

### Iteration 10: Stack budget (2 KB RAM)
* `-fstack-usage` showed `parse_unary` at **58 B per nesting level**: the
  40-byte number buffer in `parse_number` had been inlined into the
  recursive function, so every level carried it. Estimated worst case ~1.3 KB
  of stack against ~1.1 KB free: a deeply nested input could overflow the
  stack into the global variables and crash the board.
* Fixes: `parse_number`/`parse_function` marked `noinline` (buffer only exists
  at the leaf), buffer cut to 24 B; frames decoded in place (payload pointer
  instead of a 64-byte copy); resync rescan done in place (−70 B stack); reply
  cache sized to the 12-byte maximum reply (−58 B). Static RAM 925 → 805 B.
* Then **measured** instead of estimated (iteration 12): 922 B peak, 320 B spare.

### Iteration 11: Formatter without `double`, and the Arduino prototype trap
* Without `double`, the formatter's float-only scaling was correctly rounded
  only 98.3 % of the time (never more than 1 digit off, but not exact).
  Rewrote the scaling with exact 64-bit integer arithmetic (a float is
  M·2^E; ×10^k = ×5^k then shift). First attempt overflowed for small
  numbers (10^k grows too fast); splitting into 5^k fixed it. Then **measured**
  the exact range per decade instead of claiming one: 100 % from 1e-11 to
  1e24, and the test now asserts exactly that.
* **Bug caught before TinkerCAD:** compiled the generated sketch with the real
  `arduino-builder` (same as the Arduino IDE). It failed: *"'parse_term'
  cannot be used as a function"*. The IDE inserts prototypes for all
  functions above the *first* function in the file, and those prototypes
  named `parser_t`, which my merged file declared later. Arduino-Makefile
  (iteration 9) skips that step, so it had not shown up there. Fix: the
  generator moves ("hoists") private types above all functions. The `sim/`
  Makefile now always compiles with `arduino-builder`, so this cannot regress.
* Also generate a comment-free copy (44 KB instead of 70 KB) in case
  TinkerCAD struggles with the paste; it compiles to the identical binary.

### Iteration 12: Two-Uno simulation with simavr
* Built `sim/two_uno.c`: loads the compiled sketch into two simulated
  ATmega328P chips at 16 MHz, wires pin 3 → pin 2 both ways, types into each
  Serial Monitor (no line ending, as TinkerCAD does) and checks the output:
  the brief's example, errors, B-as-requester, maximum nesting, `:selftest`,
  `:stats`, link cut and restore.
* It also records the lowest stack pointer reached: **peak 922 B** on the
  board serving the deepest expression, **320 B free**. 23/23 checks pass.
* First run's transcript interleaved the two boards character by character;
  now buffered per line, so `sim/transcript.txt` reads like the two monitors.

---

## TinkerCAD log

> Fill in as you go: date, what you did, what you saw (paste Serial
> Monitor output and `:stats`, screenshots), and what you changed.

### H-1: (date)
*
