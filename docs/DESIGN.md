# Design

## Overview

```
 PC terminal --> Board A  ---- expression ---->  Board B
                 checks, sends,                  checks, evaluates,
                 waits, retries <---- result ---- replies
```

The parser and protocol have no hardware access. Each board only supplies a function that sends bytes and a function that returns the time. This is what lets the same code run on an Uno, an STM32 and a PC.

## Message format

| STX | LEN | SEQ | TYPE | Payload | CRC-16 | ETX |
|---|---|---|---|---|---|---|
| `0x02` | 1 byte | 1 byte | 1 byte | 0 to 80 bytes | 2 bytes | `0x03` |

The CRC is CRC-16/CCITT-FALSE over LEN, SEQ, TYPE and the payload.

| Type | Direction | Payload |
|---|---|---|
| 1 Evaluate | A to B | Expression text |
| 2 Result | B to A | Result text |
| 3 Error | B to A | Error code, character position |
| 4 NAK | B to A | None: "that was damaged, send it again" |

Board A sends one request at a time. The result also serves as the acknowledgement. If there is no valid reply within 500 ms, or a NAK arrives, Board A sends the request again, up to 4 attempts in total.

## Decisions

### UART for the link
- **Chosen because** both boards are equal partners, it needs two signal wires, and I had used it on the STM32 before.
- **I2C or SPI:** one board has to be the master, so Board B could not reply until asked. Board A would need to poll for the answer.
- **CAN:** has error checking and retries built in and is common on spacecraft, but the Uno has no CAN controller and it needs extra transceivers.

### Counting bytes, not searching for an end character
- **Chosen because** the payload can then contain any value.
- **Reading until a newline or ETX:** this is how our MTRX2700 serial driver worked. It breaks if the end character appears inside the message. A 10-byte message was enough, because its length byte is `0x0A`, the same as a newline.

### CRC-16, not an XOR checksum
- **Chosen because** XOR misses common errors. Two flips of the same bit position in different bytes cancel out. The PC test confirms that the CRC catches every 1-bit and 2-bit error in a sample frame.
- **Parity:** only detects an odd number of flipped bits in each byte.

### Both NAK and timeout
- A NAK makes recovery fast: about 40 ms in the Uno emulation, compared with about 520 ms for a timeout.
- The timeout is still needed, because Board B cannot send a NAK for a message it never saw.

### Board B does not remember old requests
- If a reply is lost, Board A repeats the request and Board B evaluates it again. The answer is the same, so this is safe.
- This would **not** be safe for a command such as "fire thruster". That would need Board B to recognise a repeated sequence number.

### Recursive descent parser
- **Chosen because** each precedence level is one short function, and errors can point to the exact character.
- **Shunting-yard:** avoids recursion, but handling leading minus signs and error positions is more awkward.
- **Risk:** recursion uses stack, and an Uno has 2 KB of RAM. Nesting is limited to 10 brackets. At that depth, the emulated Board B still had about 1 KB that was never touched.

### SoftwareSerial for the Uno link
- An Uno has one hardware UART, and the Serial Monitor needs it. The link uses SoftwareSerial on pins 10 and 11 instead.
- SoftwareSerial cannot send and receive at the same time. That suits this protocol, because the boards take turns.
- 9600 baud leaves plenty of timing margin.

### 38400 baud for the STM32 link
- With the 8 MHz internal clock, 115200 baud can only be reached to within 0.64%, and 38400 to within 0.16%. Both boards use internal oscillators that also drift, so the link uses the more accurate rate.

## What came from MTRX2700

| Module | Kept | Changed |
|---|---|---|
| `gpio.c`, `led.c` | All of it | Nothing |
| `button.c` | Interrupt and callback | Added a 50 ms debounce |
| `serial.c` | Port structure, interrupt-driven receive and transmit | See below |
| Framing (Assignment 1) | STX, length, data, ETX, NAK, three LED flashes on failure | Added type and sequence, replaced XOR with a CRC, added a limit on length |

Problems found while reviewing the old serial code, and the fix for each:

| Problem | Fix |
|---|---|
| Receive split messages on newline | The driver only queues bytes; `frame.c` finds the messages |
| An overrun error was never cleared, so the interrupt could repeat forever | The interrupt clears it and counts the lost byte |
| Sending while busy dropped the message silently | Sends are queued, and wait only if the queue is full |
| Assignment 1's integration boards used USART3's address with USART1's pins and clock settings | Each port's address, pins, clock and interrupt are set together in one place |
| Assignment 1 could wait forever for the rest of a reply | Every wait has a time limit |

## Limits

- One request at a time, and one pair of boards.
- Single precision: about 7 significant digits.
- No protection against a board freezing. A watchdog timer would be the next step for flight software.
- No physical hardware test yet.
