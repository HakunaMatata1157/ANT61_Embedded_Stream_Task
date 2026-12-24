#!/bin/sh
# Compiles both sketches for an Uno with the real Arduino core. Needs avr-gcc and git.
set -e
cd "$(dirname "$0")"
CORE=${CORE:-ArduinoCore-avr}
[ -d "$CORE" ] || git clone --depth 1 https://github.com/arduino/ArduinoCore-avr.git "$CORE"
FLAGS="-mmcu=atmega328p -DF_CPU=16000000L -DARDUINO=10819 -DARDUINO_AVR_UNO -DARDUINO_ARCH_AVR
  -Os -w -ffunction-sections -fdata-sections -flto
  -I$CORE/cores/arduino -I$CORE/variants/standard -I$CORE/libraries/SoftwareSerial/src"
mkdir -p build
for node in node_a node_b; do
  { echo '#include <Arduino.h>'; cat ../$node/$node.ino; } > build/$node.cpp
  avr-gcc $FLAGS -w -c -x assembler-with-cpp "$CORE/cores/arduino/wiring_pulse.S" -o build/pulse.o
  avr-g++ $FLAGS -Wall -Wextra -Wno-missing-field-initializers -std=gnu++11 -fno-exceptions -fno-threadsafe-statics -c build/$node.cpp -o build/$node.o
  for f in "$CORE"/cores/arduino/*.c; do avr-gcc $FLAGS -std=gnu11 -c "$f" -o build/$(basename "$f").o; done
  for f in "$CORE"/cores/arduino/*.cpp "$CORE"/libraries/SoftwareSerial/src/*.cpp; do
    avr-g++ $FLAGS -std=gnu++11 -fno-exceptions -fno-threadsafe-statics -c "$f" -o build/$(basename "$f").o
  done
  avr-gcc $FLAGS -Wl,--gc-sections build/$node.o build/pulse.o build/*.c.o build/*.cpp.o -lm -o build/$node.elf
  avr-objcopy -O ihex -R .eeprom build/$node.elf build/$node.hex
  avr-size build/$node.elf
done
