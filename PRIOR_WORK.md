# Prior Work and How It Was Used

This task is close to two assignments from MTRX2700 (Mechatronics 2, The
University of Sydney, 2026), both done as group projects on the STM32F3
Discovery board. **No code was copied from either repository:** this
project's modules were written new. The final version runs on Arduino Uno
(TinkerCAD), so the university work contributed lessons, not code.

## Assignment 1: Assembly lab (group of 4)

The lab covered a framed message (`STX | length | body | ETX | XOR BCC`),
ACK/NAK replies, and in the integration task a 5-second wait for ACK with
reset on NAK or timeout, all over polled UART.

| Idea kept | Change made here, and why |
|---|---|
| Start byte + length + checksum | ETX dropped (the length marks the end). XOR BCC replaced by CRC-16, because BCC misses two-bit errors in the same bit position and byte swaps (DESIGN D3) |
| ACK/NAK + timeout | The reply carries the result itself. Sequence numbers so a late reply is not mistaken for the current one, plus a reply cache so a retried request is not evaluated twice (D6) |
| Polled UART | Interrupt-buffered input (SoftwareSerial / HardwareSerial), so bytes are not missed while the program is busy |
| Baud-rate reasoning (BRR = f_clk / baud) | Used to choose 9600 for SoftwareSerial: wide timing margin on a 16 MHz Uno (D1) |

## Assignment 2: C lab (group of 4; my part: the hardware timer module and LEDs)

The lab covered modular C, a generic GPIO layer, interrupt-driven serial
with double-buffered RX and a `sendMsg`/`receiveMsg` framed protocol, and a
two-board integration task (magnetometer heading sent as a text line).

| Observation in that code | Change made here |
|---|---|
| The serial receiver ended every frame at `'\n'`, even binary `sendMsg` packets, so a data or checksum byte of `0x0A` would split a packet | Length-delimited frames: any byte value is allowed (D2). Tested with a payload made only of such bytes |
| `sendMsg()` / `sendString()` returned **silently** if a transmission was already running, so data could be lost unnoticed | Every send either completes or reports `busy`; nothing is dropped silently |
| The integration task used one USART for both debug output and board-to-board data, with no checksum and no reply | Separate channels: the Serial Monitor uses the hardware UART, the link uses SoftwareSerial. CRC-16 plus a reply to every request |
| The receiving board blocked in `uart_read_line()` forever if the sender stopped | Every wait has a timeout (500 ms reply, 30 ms inter-byte, 150 ms console idle) |
| Function pointers for callbacks and encapsulated module state (good practice from the lab) | Kept and extended: `node_io_t`, `console_io_t`. That is what let the core move from STM32 to Arduino unchanged (DEV_LOG iteration 8) |
| Timer module: object-style handle with function pointers (my part) | Not needed on Arduino (`millis()` is the timebase), but the same "hide the hardware behind an interface" idea is what makes `src/` testable on a PC |

## Third-party code used

None is copied into this repository. The sketch uses the standard Arduino
core and the bundled **SoftwareSerial** library (both LGPL, part of the
Arduino IDE and TinkerCAD). `sim/` uses **simavr** (GPL), installed
separately and not distributed here.
