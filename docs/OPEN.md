# Open questions

Where sources disagree, numbered. Each stays open until a manual, a datasheet or a hardware test
settles it, or Jake decides it (under Decided, with why); none is settled quietly. Emulators are not
evidence (Arqulators' docs/STRUCTURE.md).

## The V30MZ (Arqulators `cpu/v30`, ported from ares)

The sources:

- **NEC**: the V30MZ Preliminary User's Manual, Hardware (A13761EJ1V1UM00, 2002): Appendix A's
  clocks, chapter 1's differences from the V30HL and V30MX, chapter 5's interrupts.
- **The wiki**: the WSdev wiki's V30MZ pages (ws.nesdev.org, CC0), which mark with (!) where they
  differ from NEC's datasheet. The unmarked counts are NEC's.
- **FluBBa's CPU test**: WSCpuTest 0.7.1, which passes on real hardware. It is run here headless
  against the core, as a WonderSwan Color and as a mono WonderSwan.
- **FluBBa's timing test**: WSTimingTest 0.2.0's notes.
- **asie's ws-test-suite** (MIT): CPU tests for prefixes, interrupt timing and 80186 quirks.
- **SingleStepTests' 8086 v2_minimal** (MIT): taken on a real 8086, not a V30MZ. It is evidence
  only where NEC gives the two chips alike, and a hint elsewhere.
- **ares**: the core's source. MAME's V30MZ is read for behaviour only.

Arqulators' `tests/v30test.c` checks each clock against NEC's count, and each open timing entry
below at the core's, so a change to the core shows.

Clocks are counted from an instruction's start to the next one's. The queue is full before it and
refilled after a branch to an even address, on a 16-bit bus of 1 clock.

### Where the tests agree with the core

- **FluBBa's CPU test** passes on all of its values, as a Color and as a mono WonderSwan: logic,
  arithmetic, the rotates and shifts, BCD, the multiplies, the divides, AAM and AAD, BOUND, the
  trap, the jumps, the stack and the undefined opcodes it checks.
- **asie's interrupt-timing and 80186-quirk tests**: the core does what each expects. v30test checks
  the interrupt cases.
- **SingleStepTests' 8086 tests**: 6,803 of 6,827 agree once the documented 8086 differences are put
  aside: other instructions at 0F, 60-6F, C0, C1, C8, C9, D0-D3 /6, F6/F7 /1 and FF /7; shift counts
  masked to 5 bits; REP negating a multiply or divide. The 24 that don't:
  - 19 escapes with a memory operand (entry 12);
  - CALL SP and PUSH SP through FF (entry 23);
  - two AAMs by 0, where the 8086 sets P and the V30MZ clears it (FluBBa's test, on the chip);
  - one DAA the 8086 adjusts differently from the V30MZ (FluBBa's test passes DAA on every value).

### Decided

Jake, 2026-12-10: where a test that passes on the chip, or NEC's manual, shows ares wrong, the core
follows them. Arqulators' `cpu/v30/v30.inc` marks each place "Not ares's". Each change was checked,
instruction by instruction against the port as it was, over 8 million fuzzed instructions, to change
nothing else.

From FluBBa's CPU test, which passes on the chip (and which ares fails):

19. **Divide flags**:
    - AC, P and S are cleared, and Z is set when the remainder is 0 and the quotient's bit 0 is set.
    - In a signed 16/8 divide, P, Z and S come from the quotient instead.
    - CY and V are cleared, but an unsigned 16/8 divide, and a signed one's divide error, give back
      the last multiply's CY and V (entry 27).
    - A divide error sets them before the interrupt pushes them; Z there is entry 26.

    ares left every flag as it was.
20. **Signed divide by 0 of the lowest number**: 0x8000 / 0 (16/8) gives 0x0081 and 0x80000000 / 0
    (32/16) gives 0x00008001, with a remainder of 0 and no divide error. ares took the divide error.
21. **AAM's flags**: P, S and Z come from AL, and AC, CY and V are cleared (the 8086 agrees).
    Divided by 0, AW is left alone, AC, P and S are cleared, CY and V are the last multiply's, and Z
    is entry 28. ares took S from AW's bit 15 and Z from AW being 0, left the rest, and changed no
    flag on a divide by 0.
22. **MULU's Z by model**: on a mono WonderSwan (ASWAN), unsigned multiplies always clear Z; on a
    Color or SwanCrystal (SPHINX, SPHINX2) they always set it. ares always set it. The machine
    defines `V30_ASWAN` for the mono model.
25. **A quotient of -128 or -32768 is a divide error**, as on the 8086 (FluBBa's model of the signed
    divides, and SingleStepTests). ares took 0x80 and 0x8000 as quotients.

From NEC's manual, with no hardware measurement yet:

1. **Opcode 0x82** acts as 0x80, a byte operation on a byte immediate: NEC's encoding (1000 00sW,
   then imm8 or imm16) and the 8086 (all 9 SingleStepTests where the two differed). ares handed the
   byte ALU the immediate sign-extended to 16 bits, so the carry of ADD, ADC, SUB, SBB and CMP came
   out set for any immediate from 0x80 up.
2. **MOV m16,sreg**: 3 (NEC and the wiki), not ares's 2.
3. **POP r16 as 8F /0**: 1 (NEC and the wiki), not ares's 2. To memory, 3 as before, its clock where
   ares had it.
4. **POPA**: 8 (NEC and the wiki), not ares's 9.
5. **ENTER**: 14 with a level of 1, and 15 + 4 × level above that (NEC and the wiki: 23, 27, and 139
   at 31, as NEC's chapter 5 says too); ares took 15, and 12 + 4 × level. With 0, all give 8.
6. **LEAVE**: 2 (NEC and the wiki), not ares's 3.
7. **Jumps and calls**: JMP r16 4, JMP m16 5, JMP m16:16 10, CALL rel16 5 and CALL ptr16:16 10 (NEC
   and the wiki); ares took 5, 6, 12, 4 and 9.
8. **LOOP, LOOPE, LOOPNE not taken**: 2, 3 and 3 (NEC and the wiki); ares took 1, 2 and 2. Taken,
   all agree.
10. **BOUND (CHKIND)**: 13 in range, and 20 out of range before the interrupt (NEC and the wiki);
    ares took 14 either way. The interrupt's own clocks are entry 9.

### Behaviour

12. **The coprocessor escapes (D8-DF, NEC's FPO1)**. On hardware, with a register operand, they are
    2-byte NOPs of 1 clock (FluBBa, whose test uses only ModRM C0), as ares has them. NEC: "handled
    as a NOP". With a memory operand ares still takes only the ModRM byte. NEC's encoding table
    gives FPO1 its displacement bytes, and the 8086 takes them (19 of 35 SingleStepTests). Unsettled
    for the V30MZ.
23. **CALL and PUSH through FF with SP** (FF D4, FF F4). The 8086 uses SP as it was before the push
    in both. In ares, CALL SP jumps to SP after the push, and FF /6 pushes SP from before it. (0x54
    PUSH SP pushes SP after the decrement, on hardware (FluBBa) and in ares.) NEC says CALL memptr32
    saves PC and PS before reading the new ones, which fits ares's CALL. Unknown on the V30MZ.
24. **Interrupts in a string instruction with many prefixes**:
    - NEC's chapter 1: up to 7 prefixes work, interrupts included, and more than 7 are not
      guaranteed.
    - NEC's section 5.4: the return address goes back one byte for each kind of prefix, up to 3
      kinds.
    - asie's prefix test expects a return to the first of 9 prefixes.
    - ares goes back by the number of prefix bytes, however many.
26. **Z after a divide error**. FluBBa's test doesn't check it ("set in some weird way", his
    README). The core leaves it as it was, as ares did.
27. **What the kept CY and V of a multiply are**. FluBBa's test sets them with a multiply just
    before each 16/8 divide, so it shows only that MUL and IMUL set them. Open:
    - whether AAD's multiply sets them (the core's does, as AAD multiplies with MULU);
    - whether anything else changes them, a 32/16 divide for one;
    - what they are at power-on (the core: clear).
28. **AAM by 0's Z**. FluBBa's test, which passes on the chip, expects Z when AL is below 0x40; his
    README says Z is set when AL is above 0x3F. The core follows the test. (The 8086, which sets P
    there, can't settle it.)

### Clocks

9. **INT 3, INT imm8, INTO taken, and CHKIND out of range**: the wiki 9, 10, 13 and 20, which are
   Appendix A's counts alone. NEC's Table 5-1 gives 25 clocks for a software interrupt, "after
   execution of an instruction is aborted by an interrupt until the program branches" to the
   routine. If those 25 take in the vector's two reads and the three pushes, the totals are 34, 35,
   38 and 45, or one more each if the refill comes after them. The core, as ares, waits 25 and
   counts the reads, the pushes and the refill on top: 40, 41, 44 and 51. The same question goes for
   the divide error, the trap, NMI (26) and INT (32).
11. **IN and OUT**:
    - **Through DW**: NEC 6, as the core; the wiki 5.
    - **Through an immediate port**: NEC 6; the wiki and the core 7.
    - The wiki marks all its IN and OUT counts as differing from NEC.
13. **AAM**: NEC 17; the wiki (marked) and the core 16.
14. **DAS**: NEC 10; the wiki (marked) and the core 11.
15. **INS and OUTS**: NEC 6 and 7; the wiki (marked) and the core 5 and 5.
16. **WAIT (POLL)**: NEC "9 + 9 × the POLL pin's samplings"; the wiki 10 ("1 + 9", POLL held low on
    the WonderSwan); FluBBa's README 9; the core 10.
17. **Addresses from two registers** ([BW+IX] and the like): NEC and the core add 1 clock. FluBBa's
    timing notes measure 2 for most instructions, and 1 for LEA, LDS, LES and POP of a word.
18. **An address register changed by the instruction before** adds 1 clock (NEC, Appendix A note
    3: not for LEA, and not between PUSHes or POPs). The core doesn't model it.
