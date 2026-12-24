# make test      run the PC tests
# make sketches  rebuild the Arduino sketches from shared/ and arduino/templates/
# make stm32     build both STM32 images (needs arm-none-eabi-gcc)
CC ?= gcc

.PHONY: test sketches stm32 clean
test:
	mkdir -p build
	$(CC) -std=c99 -Wall -Wextra -Wno-missing-field-initializers -g -O1 -fsanitize=address,undefined \
	  -Ishared tests/test_shared.c shared/*.c -lm -o build/test_shared
	./build/test_shared
	python3 tools/make_sketches.py --check

sketches:
	python3 tools/make_sketches.py

stm32:
	$(MAKE) -C stm32

clean:
	rm -rf build
	$(MAKE) -C stm32 clean
