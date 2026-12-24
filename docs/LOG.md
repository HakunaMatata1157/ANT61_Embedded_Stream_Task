# Development log

## 24 December 2026

**Review of earlier work.** Read the brief and both MTRX2700 assignments. The interrupt-driven serial driver was a good base, but it split messages on newline and never cleared overrun errors. Neither project had an expression parser.

**No hardware.** Two STM32 boards were not available. Decided to demonstrate on two Unos in TinkerCAD, keep an STM32 version, and put the parser and protocol in code that both share.

**Problem 1: the result printer rounded wrongly.** The first version added 0.5 and dropped the decimals. The PC tests showed `0.09999999` printing as `0.1`. Above about 8 million, a `float` cannot hold halves, so adding 0.5 rounds to the wrong number. Changed it to compare the remainder with 0.5.

**Problem 2: the fix was not enough.** `1/3` then printed as `0.3333334`. Multiplying by 10,000,000 in `float` had already lost the last digit before any rounding. Moved that step to 64-bit integer arithmetic, which is exact here.

**Problem 3: a mistake in the tests.** The random test rejected correct results such as `1.22071e-5`, because it expected 7 digits where only 6 are printed. Corrected the test, not the code.

**TinkerCAD takes one file per board.** Copying the shared code into both sketches by hand would let them drift apart. Added `tools/make_sketches.py` to generate them, and `make test` fails if they are out of date.

**Emulation.** Ran both sketches on two emulated Unos, and both STM32 programs on two emulated F303s. Three STM32 checks failed at different points. Each was a fault in the test script, not the firmware: matching the welcome message by mistake, expecting 9 answers when 8 were sent, and log lines mixing with the values being read.

## Next

- [ ] Run in TinkerCAD and record what happens
- [ ] Try on physical boards if any become available
