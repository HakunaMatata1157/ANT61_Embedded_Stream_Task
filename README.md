# ANT61 Embedded Stream test task

Two microcontroller boards talk over a serial link. Board A sends a numerical expression, and Board B evaluates it and returns the result.

```
> -sqrt(2+4.25*8)
= -6.0   (1 attempt, 37 ms)
```

There are two implementations, which use the same parser and the same link protocol:

| Folder | Boards | Why it is here |
|---|---|---|
| [`arduino/`](arduino/) | 2 × Arduino Uno | Runs in TinkerCAD. This is the version in the demo. |
| [`stm32/`](stm32/) | 2 × STM32F3 Discovery | Register-level C, built on drivers from my MTRX2700 coursework. |
| [`shared/`](shared/) | Any | The expression parser and link protocol, with no hardware access. |

## Try it

- **Arduino:** follow [`arduino/README.md`](arduino/README.md). You need two Unos and three wires.
- **STM32:** follow [`stm32/README.md`](stm32/README.md).
- **Tests on a PC:** `make test` (needs GCC and Python 3).

## What it handles

- `+ - * /`, `sqrt()`, round brackets, leading signs (`2*-3`), spaces and exponents (`1.5e8`)
- Expressions up to 80 characters, with up to 10 nested brackets
- Clear errors that point to the character, such as `division by zero at character 2`
- Damaged, lost or incomplete messages, which are detected and sent again
- A missing board: Board A gives up after 4 attempts (about 2 seconds) and flashes its LED

Results are single precision, so expect about 7 significant digits. The Uno has no larger floating-point type, and using the same type on both boards keeps their answers alike.

## How it was tested

| Level | What was checked |
|---|---|
| PC tests | Expressions with known answers and errors; 100,000 random expressions compared with double precision; 300,000 random inputs; every 1-bit and 2-bit error in a sample frame; 20,000 requests over a noisy simulated wire |
| Two emulated Unos | The compiled sketches, running on [avr8js](https://github.com/wokwi/avr8js) with their pins connected |
| Two emulated STM32F303s | The compiled firmware, running in [Renode](https://renode.io) with its UARTs connected |

On the noisy wire, 1% of bytes were lost or changed. 19,938 of the 20,000 requests were answered correctly, 62 were reported as failed, and none returned a wrong answer.

**Not tested:** neither version has run on physical boards. The simulators do not model electrical noise or differences between the two boards' clocks.

## Documents

- [`docs/DESIGN.md`](docs/DESIGN.md): the decisions, the alternatives and the message format
- [`docs/LOG.md`](docs/LOG.md): iterations and problems, in order
- [`docs/AI_USE.md`](docs/AI_USE.md): where and how AI was used

## Credits

The STM32 drivers come from MTRX2700 Assignment 2 (Group 9: Oliver Jessup, Phurichaya Yongphiriyakul, Steven Walter, Tanish Patil). The GPIO, LED and button modules were Steven's part, and the serial module was Phurichaya's. The message framing and the ACK/NAK idea began in MTRX2700 Assignment 1, which I did with Ernie, Xinyu and Xingyuan. [`docs/DESIGN.md`](docs/DESIGN.md) lists what was kept and what changed.

The files in `stm32/CMSIS`, the startup file and the linker script are from STMicroelectronics and Arm, under the licences in their headers.
