# Design Document

## 1. Problem and requirements

Two microcontroller boards must exchange messages: Board A sends a numerical
expression, Board B evaluates it and returns the result.

| # | Requirement | Source | Where it is met |
|---|---|---|---|
| R1 | Operators `+ - * /`, `sqrt()`, round brackets | brief | `src/eval.c` |
| R2 | `-sqrt(2+4.25*8)` → `-6.0` | brief | `eval.c` + `fmt.c`; tested in `tests/`, `sim/`, `:selftest` |
| R3 | Two separate boards communicating | brief | SoftwareSerial link, `proto.c`, `node.c` |
| R4 | Reliable communication ("before they can trust these systems in space") | brief intro | CRC-16, sequence numbers, retries, duplicate suppression |
| R5 | Clear behaviour on bad input (a calculator that hangs or returns garbage on `1/0` is not reliable) | derived | error codes + position |
| R6 | Validated, with a record of the process | "What we're looking for" | `tests/`, `sim/`, `docs/TESTING.md`, `docs/DEV_LOG.md` |

**Platform:** two Arduino Uno R3 (ATmega328P: 16 MHz, 8-bit, **2 KB RAM**,
32 KB flash, no FPU), simulated in TinkerCAD Circuits (decision D0).

**Assumptions:** one expression at a time (typed by a person), ≤ 60
characters; boards close together.

## 2. Architecture

```
            Board A (requester)                          Board B (responder)
 Serial ---> console.c --> sketch_main --> node.c      node.c --> eval.c
 Monitor     (lines)       (commands)     (seq, retry) (cache)    (parse + compute)
                                            |              ^ |
                                         proto.c        proto.c
                                     (frame + CRC-16)  (decode, resync)
                                            |              ^ |
                                    SoftwareSerial --pin 3 -> pin 2--> SoftwareSerial
                                                 <-pin 2 -- pin 3---   9600 8N1
```

`src/` contains **no Arduino calls**: all I/O goes through function pointers
(`node_io_t`, `console_io_t`). The same files are compiled for the PC test
suite and, merged into one sketch, for the Uno. Only
`arduino/sketch_main.cpp` touches `Serial`, `SoftwareSerial`, `millis()` and
pins. That separation is what made the move from STM32 to Arduino cheap
(DEV_LOG iteration 8): only the glue was rewritten.

**Execution model:** the Arduino `loop()` polls everything. The
SoftwareSerial and HardwareSerial interrupts only buffer bytes. Parsing,
evaluation and printing all happen in `loop()`.

## 3. Link protocol

```
+------+------+-----+-----+------------------+--------+--------+
| SOF  | TYPE | SEQ | LEN | PAYLOAD (0..64)  | CRC_HI | CRC_LO |
| 0x02 |      |     |     |                  |        |        |
+------+------+-----+-----+------------------+--------+--------+
CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over TYPE..PAYLOAD
```

| TYPE | Name | Payload | Sent by |
|---|---|---|---|
| 0x01 | EVAL_REQ | ASCII expression, no terminator | requester |
| 0x02 | EVAL_RSP | `status` (u8), `err_pos` (u8), `value` (float32, little-endian) | responder |
| 0x05 / 0x06 | PING / PONG | empty | either |
| 0x15 | NAK | reason (u8): 1 CRC, 2 LEN, 3 TYPE | node that received a corrupt frame while idle |

**Exchange (stop-and-wait ARQ):**

```
A: EVAL_REQ seq=7 ──────────────X (lost)
   ... 500 ms timeout ...
A: EVAL_REQ seq=7 ─────────────────────> B evaluates, caches reply
A:            <──────── X (reply lost)    EVAL_RSP seq=7
   ... 500 ms timeout ...
A: EVAL_REQ seq=7 ─────────────────────> B: same seq + same CRC -> duplicate,
A:            <─────────────────────────    re-send cached EVAL_RSP (no re-eval)
A: reply matched to seq=7 -> print result (exactly one reply delivered)
```

* Up to 4 attempts × 500 ms. The longest exchange (66-byte request + 12-byte
  reply) takes ~81 ms at 9600 baud. After 4 attempts the user is told there
  was no reply and which wires to check.
* A corrupt frame or a NAK while waiting brings the retry forward to 40 ms,
  **at most once per attempt** (DEV_LOG iteration 4).
* A partial frame is discarded after a 30 ms silence.
* Replies with the wrong `SEQ` (late duplicates) are counted and ignored.

## 4. Design decisions

Each decision lists the options considered and why the others were rejected.

### D0. Platform: Arduino Uno in TinkerCAD (changed from STM32F3)

The first version targeted two STM32F3 Discovery boards (Cortex-M4F,
40 KB RAM, hardware FPU). Two STM32 boards were not available, so the
target became **two Arduino Unos in TinkerCAD**, a free browser simulator
that anyone reviewing the work can open and run.

That forced real constraints, each handled below: **2 KB RAM** (D12), **no
FPU and no `double`** (D4, D10), **16-bit `int`** (DEV_LOG iteration 9), only
**one code file** per board (D9), and only TinkerCAD's bundled libraries.

### D1. Physical link: SoftwareSerial (UART) on pins 2/3

| Option | For | Against |
|---|---|---|
| **SoftwareSerial (chosen)** | UART semantics (point-to-point, symmetric); leaves the hardware UART free for the Serial Monitor console; bundled with TinkerCAD and the Arduino IDE | Bit-banged: **half-duplex** in practice (it disables interrupts while sending a byte, so it cannot receive at the same time) and limited speed. Fine for stop-and-wait, where only one side talks at a time |
| Hardware Serial (pins 0/1) | Hardware UART, full duplex, robust | The Uno has only one, and it *is* the Serial Monitor. Protocol bytes and console text would share one line and corrupt each other |
| I²C (`Wire`) | Hardware, built-in ACK, works in TinkerCAD | Master/slave: Board B cannot start a transfer, so A would have to poll for the result, and the symmetric design (D8) is impossible. Kept as the **fallback** if TinkerCAD's SoftwareSerial proved unreliable |
| SPI | Fast | Master/slave, 4 wires, no flow control; speed not needed for ~20-byte messages |

**Baud rate 9600:** SoftwareSerial on a 16 MHz Uno is dependable to about
38400. 9600 leaves a wide timing margin (TinkerCAD's simulation timing is
not guaranteed) and is still only ~25–80 ms per exchange.

**Consequence:** a one-board loopback test (pin 3 to pin 2 on the same board)
is impossible with SoftwareSerial, because it cannot receive while sending.
`sim/` provides a two-board test instead.

### D2. Framing: length-delimited frames with SOF + CRC-16

| Option | Why rejected / chosen |
|---|---|
| Newline-terminated text (MTRX2700 C lab) | In that design even *binary* packets ended at `'\n'`, so any data or checksum byte equal to `0x0A` cut the frame short. No error detection |
| STX…ETX + XOR BCC (MTRX2700 assembly lab) | `0x03` in the data looks like ETX; BCC misses many errors (D3) |
| COBS / SLIP byte stuffing | Robust and self-synchronising, a strong alternative. Rejected for the extra encode/decode stage and less readable hex dumps, at little benefit for messages this small |
| **SOF + explicit LEN + CRC (chosen)** | Any byte may appear in the payload. A wrong LEN is caught by the CRC. On error the decoder **rescans** the rejected bytes for the next SOF, so a stray `0x02` in noise cannot swallow a real frame behind it (`test_noise_and_resync`) |

### D3. Error detection: CRC-16/CCITT-FALSE

* **XOR BCC rejected:** two flips in the same bit position of two bytes cancel
  out; swapped bytes are not detected at all.
* **CRC-16 chosen:** detects all 1- and 2-bit errors and all bursts ≤ 16 bits
  in these frames, and anything else with probability 1 − 1/65536.
  Verified exhaustively for 1- and 2-bit errors (`test_bit_errors_detected`).
* **Computed bit by bit, not with a lookup table:** the table would cost 512 B
  of flash (fine) but is unnecessary. At 9600 baud a byte arrives every
  ~1 ms, and 8 shift steps take ~1 µs.

### D4. Number type: `float`

On the ATmega328P, avr-gcc makes `double` the same 32-bit float, so
**`float` is the only real-number type**. All arithmetic is done in software
(no FPU). That's fast enough: a full evaluation takes well under 1 ms.
Precision is about 7 significant digits, ample for the brief. The PC tests
also use `float`, so they test the same precision the Uno has.

Alternatives: **fixed-point** (exact for money-like values, but `sqrt`,
division and range all need care, so rejected); **a 64-bit software double**
(not provided by avr-libc, so rejected).

Consequence, handled on purpose: `1e39` or `1e30*1e30` exceed the float range
and return `result out of range` instead of a wrong number.

### D5. Parser: recursive descent, evaluated in one pass

| Option | Notes |
|---|---|
| **Recursive descent (chosen)** | One small function per precedence level, mirroring the grammar in `eval.h`. Unary minus, right-associative `^` and functions are natural; errors know their exact position |
| Shunting-yard | No recursion, but unary minus and functions need extra state; easier to get subtly wrong |
| Token list + syntax tree | Needs token and node storage, which is scarce in 2 KB RAM |

**Recursion on a 2 KB machine:** every recursive path passes a depth counter
limited to **16** (`EVAL_MAX_DEPTH`). The first version measured **58 B of
stack per nesting level**, because the 40-byte number buffer had been
inlined into the recursive function. Moving it out (`EVAL_NOINLINE`) and
shrinking it brought the total down. Measured on the simulated Uno: the
worst case (16-deep request received over the link) peaks at **922 B of
stack**, leaving **320 B free** (`sim/`).

**Semantics** (as in maths and Python): `-2^2 = -4`, `2^3^2 = 512`,
left-associative `- /`, no implicit multiplication (`2(3)` is an error).

### D6. Reliability: stop-and-wait with sequence numbers and a reply cache

* **Fire-and-forget rejected:** one lost byte means A never answers the user.
* **Sliding window rejected:** pipelining needs buffers the Uno doesn't have,
  and a person types one expression at a time.
* **Chosen:** sequence numbers, timeout and retry. The responder caches its
  last reply and re-sends it when the same request (same SEQ **and** frame
  CRC) arrives again, so a lost *reply* never causes a second evaluation.
  Matching the CRC too means a board that restarted and reuses a SEQ with a
  *different* expression gets a fresh answer, not a stale one.

### D7. Result encoding: binary float32 plus a status byte

ASCII text was rejected: Board B would format, and Board A would parse it
again, losing precision twice, and errors would be detected by matching
strings. The reply carries `status`, `err_pos` and the raw IEEE-754 float,
packed explicitly little-endian with shifts (not by copying a struct, whose
layout is compiler-defined). Board A formats it for display.

### D8. Same sketch on both boards (symmetric nodes)

Two different sketches were rejected: loading the wrong one onto a board is a
classic mistake. Every board is both requester and responder, so whichever
one you type into is "A" (`test_both_directions`, sim step 4).

### D9. Single-file sketch generated from tested modules

TinkerCAD takes one code file per Arduino. Writing one 2000-line file by hand
was rejected: it could not be unit tested on a PC. Instead the modules in
`src/` are tested, and `tools/build_sketch.py` **merges** them into the
`.ino` (the "amalgamation" technique used by SQLite). The generator also:
* fails on duplicate `static` function names (all modules share one file);
* **hoists private types** above all functions. The Arduino IDE and TinkerCAD
  insert function prototypes before the first function in the file, and a
  prototype that names a type declared later fails to compile. This was
  found by compiling with the real `arduino-builder` (DEV_LOG iteration 11).
* `--check` confirms the committed `.ino` matches the sources.

### D10. Own number formatter (exact rounding without `double`)

avr-libc's `printf` has no `%f`, and `Serial.print(x, 2)` prints a fixed
number of decimals (`-6.00`, or `0.00` for 0.000012). `fmt_real()` prints up
to 6 significant digits in the brief's style (`-6.0`). With no `double`
available, the scaling step is done **exactly with 64-bit integers**: a float
is M·2^E, and ×10^k is written as ×5^k then a shift by k. Result: correctly
rounded for every value from 1e-11 to 1e24 (tested on 90,000 random floats),
and never more than 1 out in the last digit outside that range.

### D11. Console input without a line ending

TinkerCAD's Serial Monitor (and the Arduino IDE's "No line ending" setting)
sends the typed text **without** CR or LF. A reader that waits for `'\n'`
would wait forever. `console.c` accepts CR, LF or CRLF, *or* treats 150 ms of
silence as the end of the line. These monitors send the whole line in one
burst, so a pause reliably marks the end.

### D12. Fitting in 2 KB of RAM

* All constant text in flash: `F("…")`, `PSTR`, `PROGMEM` for the error
  strings and self-test vectors. On AVR, string literals are otherwise copied
  into RAM at start-up.
* No `String` class and no `malloc`: no heap fragmentation, so RAM use is fixed
  and known at compile time.
* Frames are decoded **in place**: the payload pointer points into the receive
  buffer instead of being copied (saves 64 B).
* The resync rescan works in place (saves a 70-byte stack buffer).
* The reply cache holds 12 bytes (the largest reply), not a full frame.
* Limits sized to fit: 60-character expressions, 64-byte payload, depth 16.

Result: **805 B static + 922 B worst-case stack = 1727 of 2048 B**.

## 5. Resource usage (ATmega328P, measured)

| | Used | Available |
|---|---|---|
| Flash | 19,756 B (61 %) | 32,256 B |
| RAM, static | 805 B (39 %) | 2,048 B |
| RAM, stack worst case | 922 B (16-deep expression served over the link) | 1,243 B left after static |
| Spare at worst case | **320 B** (margin for interrupt handlers) | |

## 6. Limitations and future work

* SoftwareSerial is half-duplex. If both boards sent a request at exactly the
  same moment, bytes could collide; the CRC and retries recover. A board with
  two hardware UARTs (Arduino Mega) would remove this.
* One request in flight per board.
* `float` precision (D4).
* For a flight-like system: an RS-422 or CAN physical layer (differential, noise
  tolerant), a watchdog timer to recover from a hang, and error counters kept
  across resets.
* The original STM32 version (Cortex-M4F, hardware FPU, UART4) is in the
  history in DEV_LOG iterations 1–7. The same `src/` modules ran there; only
  the glue differed.
