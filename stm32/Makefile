# make            build build/node_a.elf and build/node_b.elf
# make flash-a    program Board A over ST-LINK (needs st-flash)
# make flash-b    program Board B
CROSS ?= arm-none-eabi-
CC     = $(CROSS)gcc
CPU    = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS = $(CPU) -std=c11 -Os -g -Wall -Wextra -ffunction-sections -fdata-sections \
         -DSTM32F303xC -IInc -isystem CMSIS -I../shared
LDFLAGS = $(CPU) -T STM32F303VCTX_FLASH.ld -Wl,--gc-sections --specs=nano.specs --specs=nosys.specs

DRIVERS  = clock gpio led serial syscalls
NODE_A   = node_a button $(DRIVERS) requester frame status_text blinker
NODE_B   = node_b $(DRIVERS) responder frame calc blinker

VPATH = Src ../shared Startup

all: build/node_a.elf build/node_b.elf
	$(CROSS)size $^

build/node_a.elf: $(NODE_A:%=build/%.o) build/startup_stm32f303vctx.o
build/node_b.elf: $(NODE_B:%=build/%.o) build/startup_stm32f303vctx.o
build/%.elf:
	$(CC) $(LDFLAGS) $^ -lm -o $@
	$(CROSS)objcopy -O binary $@ $(@:.elf=.bin)

build/%.o: %.c | build
	$(CC) $(CFLAGS) -MMD -c $< -o $@
build/%.o: %.s | build
	$(CC) $(CPU) -c $< -o $@
build:
	mkdir -p build

flash-a flash-b: flash-%: build/node_%.elf
	st-flash --reset write build/node_$*.bin 0x8000000

clean:
	rm -rf build

.PHONY: all clean flash-a flash-b
.SECONDARY:
-include $(wildcard build/*.d)
