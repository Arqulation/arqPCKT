# Open questions

Where sources disagree, numbered. Each stays here until a manual, a datasheet or a hardware test
settles it; none is settled quietly. Emulators are not evidence (Arqulators' docs/STRUCTURE.md).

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

Arqulators' `tests/v30test.c` checks each timing entry below at ares's count, so a change to the
core shows.

Clocks are counted from an instruction's start to the next one's. The queue is full before it and
refilled after a branch to an even address, on a 16-bit bus of 1 clock.

### Where the tests agree with the core

- **FluBBa's CPU test** passes on all of its values for:
  - logic, INC and DEC, ADD, SUB, CMP, NEG, ADC and SBB;
  - the rotates and shifts by CL, including counts of 0 and over 31;
  - AAA, AAS, DAA, DAS and AAD;
  - BOUND, the BRK trap, the conditional jumps;
  - the stack: PUSH and POP SP, PUSHA, POPA, ENTER and LEAVE;
  - the signed multiplies on both models, and the unsigned ones on the Color;
  - the undefined opcodes it checks: 0x0F, 0x63-0x67, 8C/8E with bit 5 set, LEA, LDS and LES with a
    register operand, 8F C0, WAIT, C0/C1 F0, F6/F7 C8, FE /2-/6 and FF F8.

  Its failures are entries 19 to 22.
- **asie's interrupt-timing and 80186-quirk tests**: the core does what each expects. v30test now
  checks the interrupt cases.
- **SingleStepTests' 8086 tests**: 6,791 of 6,827 agree once the documented 8086 differences are put
  aside: other instructions at 0F, 60-6F, C0, C1, C8, C9, D0-D3 /6, F6/F7 /1 and FF /7; shift counts
  masked to 5 bits; REP negating a multiply or divide; a quotient of -128 trapping. The 36 that
  don't are entries 1, 12, 21 and 23, plus one DAA the 8086 adjusts differently from the V30MZ
  (FluBBa's test passes DAA on every value).

### Behaviour

1. **Opcode 0x82** (group 1 on a byte, with a sign-extended byte immediate). ares hands the byte ALU
   the immediate sign-extended to 16 bits, so the carry of ADD, ADC, SUB, SBB and CMP comes out set
   for any immediate from 0x80 up. MAME masks it to 8 bits, so 0x82 acts as 0x80; so does the 8086
   (all 9 SingleStepTests where the two differ). The wiki doesn't list 0x82, and FluBBa's test
   doesn't use it. The core keeps ares's; ares's looks like a bug.
12. **The coprocessor escapes (D8-DF, NEC's FPO1)**. On hardware, with a register operand, they are
    2-byte NOPs of 1 clock (FluBBa, whose test uses only ModRM C0), as ares has them. NEC: "handled
    as a NOP". With a memory operand ares still takes only the ModRM byte. NEC's encoding table
    gives FPO1 its displacement bytes, and the 8086 takes them (19 of 35 SingleStepTests). Unsettled
    for the V30MZ.
19. **Divide flags**. On hardware (FluBBa), a divide sets flags NEC calls undefined:
    - AC, P and S are cleared.
    - Z is set when the remainder is 0 and the quotient's bit 0 is set.
    - CY and V are cleared, except in a 16/8 divide, which leaves them from the last multiply.
    - A divide error sets them the same way.

    ares leaves every flag as it was. FluBBa's test fails on each of the four divides on both
    models, on every flag but DIR, IE and BRK, and on hundreds of values (the run stops counting at
    400 a test).
20. **Signed divide by 0 of the lowest number**. On hardware, 0x8000 / 0 (16/8) gives 0x0081 and
    0x80000000 / 0 (32/16) gives 0x00008001, with no divide error (FluBBa's README; his test fails
    the core on the 32/16 one). ares takes the divide error.
21. **AAM's flags**:
    - **On hardware** (FluBBa), and on the 8086: P, S and Z come from AL, and AC, CY and V are
      cleared.
    - **On a divide by 0** (hardware): Z is set when AL is over 0x3F, and CY and V are left from the
      last multiply.
    - **ares**: S comes from AW's bit 15 and Z from AW being 0, the others are left alone, and a
      divide by 0 changes no flag.

    FluBBa's test fails the core on V, Z, AC and CY, on both models.
22. **MULU's Z by model**. On a mono WonderSwan (ASWAN), unsigned multiplies always clear Z. On a
    Color or SwanCrystal (SPHINX), they always set it (FluBBa). ares always sets it, so FluBBa's
    test fails both unsigned multiplies on the mono model only, on Z alone. The core needs a model
    setting.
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

### Clocks

2. **MOV m16,sreg**: NEC and the wiki 3, ares 2.
3. **POP r16 as 8F /0**: NEC and the wiki 1, ares 2. (The 58+r form is 1 in all three.)
4. **POPA**: NEC and the wiki 8, ares 9.
5. **ENTER**: NEC and the wiki 14 with a level of 1, and 15 + 4 × level above that (23, 27); ares
   15, 20, 24. With 0, all give 8.
6. **LEAVE**: NEC and the wiki 2, ares 3.
7. **Jumps and calls**: NEC and the wiki give JMP r16 4, JMP m16 5, JMP m16:16 10, CALL rel16 5 and
   CALL ptr16:16 10; ares gives 5, 6, 12, 4 and 9.
8. **LOOP, LOOPE, LOOPNE not taken**: NEC and the wiki 2, 3 and 3, ares 1, 2 and 2. Taken, all
   agree.
9. **INT 3, INT imm8, INTO taken**: the wiki 9, 10 and 13, which are Appendix A's counts alone.
   NEC's Table 5-1 adds 25 clocks for a software interrupt, from the instruction to the branch into
   the routine. Together they suggest 34, 35 and 38. ares gives 40, 41 and 44: it waits 25, then
   counts the two vector reads, the three pushes and the refill on top.
10. **BOUND (CHKIND) in range**: NEC and the wiki 13, ares 14. Out of range, NEC 20 (and Table 5-1).
11. **IN and OUT**:
    - **Through DW**: NEC 6, as ares; the wiki 5.
    - **Through an immediate port**: NEC 6; the wiki and ares 7.
    - The wiki marks all its IN and OUT counts as differing from NEC.
13. **AAM**: NEC 17; the wiki (marked) and ares 16.
14. **DAS**: NEC 10; the wiki (marked) and ares 11.
15. **INS and OUTS**: NEC 6 and 7; the wiki (marked) and ares 5 and 5.
16. **WAIT (POLL)**: NEC "9 + 9 × the POLL pin's samplings"; the wiki 10 ("1 + 9", POLL held low on
    the WonderSwan); FluBBa 9; ares 10.
17. **Addresses from two registers** ([BW+IX] and the like): NEC and ares add 1 clock. FluBBa's
    timing notes measure 2 for most instructions, and 1 for LEA, LDS, LES and POP of a word.
18. **An address register changed by the instruction before** adds 1 clock (NEC, Appendix A note
    3: not for LEA, and not between PUSHes or POPs). ares doesn't model it.
