# LLM Usage Disclosure

The brief allows LLMs but asks where and how they were used. This file is
the record.

> **Note to self (Tanish), delete before submitting:** this version was
> written by Claude (Anthropic). Edit it so it truthfully describes what you
> did yourself afterwards: TinkerCAD testing, changes, decisions you
> questioned or overrode. Be ready to explain every module in the interview
> without notes.

## Tool

Claude (Anthropic), used in a chat session on 21–22 December 2026.

## What the LLM did

| Area | LLM contribution | My contribution |
|---|---|---|
| Understanding the task | Summarised the brief and compared it with my two MTRX2700 assignment specs | Supplied the brief, lab specs and old repos; chose C |
| Reviewing old code | Read both MTRX2700 repos and listed the weaknesses (`PRIOR_WORK.md`) | |
| Platform | Ported from STM32 to Arduino Uno / TinkerCAD when I said I only had TinkerCAD | Decided to use TinkerCAD |
| Architecture and decisions | Proposed the layering, protocol, symmetric sketch, single-file generator and the alternatives in `DESIGN.md` | *(add: which ones you questioned or changed)* |
| Source code | Wrote first versions of everything in `src/`, `arduino/`, `tools/`, `tests/` and `sim/` | *(add: what you changed after TinkerCAD testing)* |
| Testing | Wrote and ran the host tests, the Windows cross-compile, the arduino-builder build and the two-Uno simulation | *(add: TinkerCAD runs, T1–T12, R1–R6)* |
| Debugging | Found and fixed the problems in `DEV_LOG.md` iterations 2–12 by running those tests | |
| Documentation | Drafted all of `docs/` and the README | *(add: edits)* |

## How the output was checked

LLM-written code was not trusted on sight:
* Every portable module has host tests run with AddressSanitizer and UBSan,
  plus randomised and fuzz tests (`docs/TESTING.md`). Several real defects were
  found this way (`DEV_LOG.md`).
* The sketch was compiled for the Uno with the real Arduino core and
  `arduino-builder`, which caught a compile error that TinkerCAD would have
  hit (iteration 11).
* The compiled sketch was run on two simulated ATmega328P chips with
  simavr. The stack use was measured, not assumed.
* `tools/hil_test.py` checks results against Python's arithmetic, which is
  independent of the C code.
* *(add: TinkerCAD results)*
