# Two-Arduino simulation (Linux / WSL only).
#
# Builds the generated sketch for the Arduino Uno with the real Arduino core
# (via Arduino-Makefile), then runs it on TWO simulated ATmega328P chips
# with simavr, wired like the TinkerCAD circuit.
#
# One-time setup (Ubuntu / WSL):
#   sudo apt install gcc-avr avr-libc arduino-core-avr arduino-mk \
#                    arduino-builder arduino-ctags simavr libsimavr-dev libelf-dev
#
#   make        1. compile both sketches with arduino-builder, the same tool
#                  as the Arduino IDE, INCLUDING its automatic prototype
#                  generation (TinkerCAD does the same step)
#               2. build the sketch for the Uno, run it on two simulated
#                  ATmega328P chips, write transcript.txt
#   make clean

ROOT     := ..
INO      := $(ROOT)/arduino/ANT61_Calculator/ANT61_Calculator.ino
BUILD    := $(abspath build)
SKETCH   := $(BUILD)/sketch
ELF      := $(SKETCH)/build-uno/sketch_.elf

COMPACT  := $(ROOT)/arduino/ANT61_Calculator_compact/ANT61_Calculator_compact.ino
AB_FLAGS := -hardware /usr/share/arduino/hardware -hardware /usr/share/arduino-builder \
            -tools /usr/bin -tools /usr/share/arduino-builder \
            -libraries /usr/share/arduino/hardware/arduino/avr/libraries \
            -fqbn arduino:avr:uno -warnings all

all: ide run

# Compile exactly like the Arduino IDE (fails on prototype/ordering problems)
ide:
	@for f in $(INO) $(COMPACT); do \
	  n=$$(basename $$f .ino); mkdir -p $(BUILD)/ide/$$n $(BUILD)/ide/$$n-build $(BUILD)/ide/libs; \
	  cp $$f $(BUILD)/ide/$$n/; \
	  arduino-builder $(AB_FLAGS) -built-in-libraries $(BUILD)/ide/libs \
	    -build-path $(BUILD)/ide/$$n-build -compile $(BUILD)/ide/$$n/$$n.ino \
	    > $(BUILD)/ide/$$n.log 2>&1 || { grep -E 'error' $(BUILD)/ide/$$n.log; exit 1; }; \
	  if grep -q "$$n.ino.*warning" $(BUILD)/ide/$$n.log; then grep "$$n.ino.*warning" $(BUILD)/ide/$$n.log; exit 1; fi; \
	  echo "arduino-builder: $$n.ino OK -- $$(grep -o 'Sketch uses [0-9]* bytes' $(BUILD)/ide/$$n.log), $$(grep -o 'Global variables use [0-9]* bytes' $(BUILD)/ide/$$n.log)"; \
	done

# Arduino-Makefile needs the sketch in a folder of the same name
$(ELF): $(INO)
	mkdir -p $(SKETCH)
	cp $(INO) $(SKETCH)/sketch.ino
	printf 'ARDUINO_DIR = /usr/share/arduino\nBOARD_TAG = uno\nARDUINO_LIBS = SoftwareSerial\nCXXFLAGS += -fstack-usage\ninclude /usr/share/arduino/Arduino.mk\n' > $(SKETCH)/Makefile
	$(MAKE) -C $(SKETCH) > $(BUILD)/arduino_build.log 2>&1 || (tail -30 $(BUILD)/arduino_build.log; exit 1)
	@grep -E 'Program:|Data:' $(BUILD)/arduino_build.log

$(BUILD)/two_uno: two_uno.c
	mkdir -p $(BUILD)
	$(CC) -O2 -Wall -o $@ $< -lsimavr -lelf -lm

run: $(ELF) $(BUILD)/two_uno
	$(BUILD)/two_uno $(ELF) $$(avr-nm $(ELF) | awk '$$3=="__bss_end"{print $$1}' | sed 's/^00800//') transcript.txt

clean:
	rm -rf $(BUILD) transcript.txt

.PHONY: all ide run clean
