# Use of AI

I used Claude (Anthropic) for this task.

| Area | What the AI did |
|---|---|
| Review | Read the brief and my MTRX2700 repositories, and pointed out problems in the old serial code |
| Code | Wrote `shared/`, the Arduino sketches and `tools/`. Rewrote `serial.c`, edited `button.c`, and wrote the STM32 main programs and `clock.c`, starting from the MTRX2700 drivers |
| Tests | Wrote and ran the PC tests and both emulator tests |
| Documents | Drafted the README files, design document and log |

**My decisions:** using two Arduinos in TinkerCAD because I had no STM32 boards, delivering both an Arduino and an STM32 version, and basing them on my MTRX2700 work.

**Not written by AI for this task:** `gpio.c`, `led.c` and the original versions of `button.c` and `serial.c`, which are MTRX2700 group work, and the vendor files in `stm32/CMSIS`.

<!-- Before submitting: add what you checked, changed or decided yourself after this first version. -->
