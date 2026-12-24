# STM32 version (STM32F3 Discovery)

Register-level C for the STM32F303VCT6, without HAL.

## Wiring

| Board A | Board B |
|---|---|
| PC10 (USART3 TX) | PC11 (USART3 RX) |
| PC11 (USART3 RX) | PC10 (USART3 TX) |
| GND | GND |

Each board's console is USART1 on PC4/PC5, which reaches the PC through the ST-LINK USB port. Open it at 115200 baud. The link between the boards runs at 38400 baud.

## Build and flash

```sh
make            # needs arm-none-eabi-gcc
make flash-a    # needs st-flash
make flash-b
```

In STM32CubeIDE, use **File > New > Makefile Project with Existing Code** and choose this folder. Keep `shared/` beside it. I have not tested this route.

## Use

- Type an expression on Board A's terminal and press Enter, or press the blue button to send the example from the brief.
- Board B's LEDs count the requests it has answered, in binary.
- All eight LEDs flash three times on Board A if Board B does not answer, and on Board B if a damaged frame arrives.
- `!crc` and `!drop` work as in the Arduino version.

## Code layout

| File | Purpose |
|---|---|
| `Src/node_a.c`, `Src/node_b.c` | The two programs |
| `Src/serial.c` | Interrupt-driven UART with receive and transmit queues |
| `Src/button.c`, `Src/led.c`, `Src/gpio.c` | Discovery board inputs and outputs |
| `Src/clock.c` | Millisecond clock and FPU |

## Emulator test

Needs [Renode](https://renode.io) (used with 1.15.3).

```sh
make && python3 simulation/pair_test.py /path/to/renode
```

Renode has no F303 model, so `simulation/stm32f303.repl` describes the parts used here with matching models from related chips. It does not check baud rates, pin routing or clock enables, so the test reads those registers back and checks their values.
