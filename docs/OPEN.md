# Open questions

Where sources disagree, numbered. Each stays open until a manual, a datasheet or a hardware test
settles it, or the maintainer decides it (under Decided, with why); none is settled quietly. Emulators are not
evidence (Arqulators' docs/STRUCTURE.md).

## The V30MZ (Arqulators `cpu/v30`, ported from ares)

The sources:

- **NEC**: the V30MZ Preliminary User's Manual, Hardware (A13761EJ1V1UM00, 2002): Appendix A's
  clocks, chapter 1's differences from the V30HL and V30MX, chapter 5's interrupts.
- **The wiki**: the WSdev wiki's V30MZ pages (ws.nesdev.org, CC0), which mark with (!) where they
  differ from NEC's datasheet. The unmarked counts are NEC's.
- **FluBBa's CPU test**: WSCpuTest 0.7.6, which passes on real hardware. It is run here headless
  against the core, as a WonderSwan Color and as a mono WonderSwan.
- **FluBBa's timing test**: WSTimingTest 0.4.0, whose results are his WonderSwan Color's, and its
  notes. Run here the same way (entry 103).
- **asie's ws-test-suite** (MIT): CPU tests for prefixes, interrupt timing and 80186 quirks.
- **SingleStepTests' 8086 v2_minimal** (MIT): taken on a real 8086, not a V30MZ. It is evidence
  only where NEC gives the two chips alike, and a hint elsewhere.
- **ares**: the core's source. MAME's V30MZ is read for behaviour only.

Arqulators' `tests/v30test.c` checks each clock against NEC's count, and each open timing entry
below at the core's, so a change to the core shows.

Clocks are counted from an instruction's start to the next one's. The queue is full before it and
refilled after a branch to an even address, on a 16-bit bus of 1 clock.

### Where the tests agree with the core

- **FluBBa's CPU test** passes on all of its values but the far call and far jump through a register
  (entry 102), as a WonderSwan Color: logic, arithmetic, the rotates and shifts, BCD, the multiplies, the
  divides, AAM and AAD, BOUND, the trap, the jumps, the stack and the other undefined opcodes it checks.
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

The maintainer, 2026-12-10: where a test that passes on the chip, or NEC's manual, shows ares wrong, the core
follows them. Arqulators' `cpu/v30/v30.inc` marks each place "Not ares's". Each change was checked,
instruction by instruction against the port as it was, over 8 million fuzzed instructions, to change
nothing else.

From FluBBa's CPU test, which passes on the chip (and which ares fails):

19. **Divide flags**:
    - AC, P and S are cleared, and Z is set when the remainder is 0 and the quotient's bit 0 is set.
    - In a signed 16/8 divide, P, Z and S come from the quotient instead.
    - CY and V are the last multiply's of the divide's size (entry 27), but a signed 16/8 divide
      without an error clears them.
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

26. **Z after a divide error** depends on the dividend's top bits, on the numbers' sizes without their
    signs: those above the last 2 (unsigned) or 4 (signed) quotient bits' worth of divisor. It is set
    where they are an odd multiple of the divisor, or of the divisor less 2^8 (16/8) or 2^16 (32/16);
    divided by 0, where the divisor's width of them is 0. FluBBa's README lists the cases one by one; the
    core's rule gives the same as the list for every 16/8 pair and for 60 million 32/16 ones. ares left Z.
27. **The CY and V a divide gives back** are kept for each size: an 8 x 8 multiply's for the 16/8 divides
    and AAM by 0, a 16 x 16 one's (IMUL with an immediate too) for the 32/16 ones. AAD's multiply is kept
    as a 16 x 16 one, carrying from 0x8000 up.
104. **Repeated string instructions**: 5 clocks, and each step 6 (INM, OUTM, LDM, STM), 7 (MOVBK), 9 (CMPM)
    or 10 (CMPBK), as NEC's Appendix A has them and FluBBa's timing test measures. NEC gives REPNE CMPBK 9
    a step, where the chip takes 10. Before an instruction that doesn't repeat, a repeat prefix takes
    nothing (the same test). ares took 4 for the prefix always, and 3 to 6 a step.

From NEC's manual. FluBBa's timing test has measured some of them since, and gives ares's counts for 4, 6,
10 and most of 7 (entry 103):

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
105. **The kept CY and V at power-on**, and whether anything but a multiply changes them. The core clears
    them, and changes them nowhere else. (Which multiplies set them is settled: 27, Decided.)
28. **AAM by 0's Z**. FluBBa's test, which passes on the chip, expects Z when AL is below 0x40; his
    README says Z is set when AL is above 0x3F. The core follows the test. (The 8086, which sets P
    there, can't settle it.)

102. **The far call and far jump through a register** (FF /3 and FF /5 with mod 3), undefined. FluBBa's
    CPU test finds them reading their target from memory, at an address the register forms make (BW + AW
    for FF D8), as LEA, LDS and LES do. The core takes the register for the offset.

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

103. **FluBBa's timing test**: 358 of its 407 rows match his WonderSwan Color, and he allows a result to be
    one off on a console too. A row times 1,000 runs, about 4 lines a clock. The rows that don't match:
    - **POPA, LEAVE, JMP m16 and BOUND in range**: the console takes a clock more, 9, 3, 6 and 14; **CALL
      rel16, ptr16:16, m16 and m16:16**: a clock less, 4, 9, 5 and 11. All but the last two are ares's
      counts, which the core left for NEC's (Decided, 4, 6, 7 and 10), so the two sources disagree.
    - **IN and OUT through DW**: 5, the wiki's count (entry 11).
    - **Addresses from two registers**: a clock more (entry 17), 17 rows; and one where the register was
      changed just before (entry 18).
    - **LDS, LES and LEA with a register operand**: a clock less.
    - **BOUND with a register operand** (62 D7), undefined: the console finds its bounds at the address LEA
      makes of it, in range; the core takes the register for them, and takes the interrupt.
    - **Interrupts** (INT 3, INT imm8, CHKIND's, BRKV's, AAM's and the divides', the trap, the serial
      interrupt) and **HLT**: 1 to 3 clocks either way (entry 9), but for a 32/16 divide's error, 4 and 6
      fewer than the core's.
    - **A short loop, AAA**: 31 lines, not 27; and one line off.

## The WonderSwan machine (`src/ws`, ported from ares)

`src/ws` is ares's WonderSwan, WonderSwan Color, SwanCrystal and Pocket Challenge V2 (ares-emu/ares
0aafd85, `ares/ws`, with mia's cartridge analysis) in C, in ares's default mode (Pixel Accuracy off).
It is checked against ares itself, built out of tree and run headless with the same start and the same
buttons: the picture of every frame, the sound sample by sample, and the CPU's registers and clock
before every instruction. That check builds the port with the V30MZ as first ported (Arqulators
41a78da), whose clocks are ares's; the core as it is now takes NEC's clocks where they differ (the
V30MZ's Decided list above), so its timing differs from ares's by design. Over the No-Intro
WonderSwan and WonderSwan Color sets and MAME's Pocket Challenge V2 list (279 games), 3,000 frames
each with scripted buttons, all 279 match ares in every frame's picture and in the sound as one
stream, with the check's build of the port reading the buttons where ares does (entry 30, Decided
below). Where the port does what ares doesn't, or ares and another source disagree, it is listed here.

The sources: the **WSdev wiki** (ws.nesdev.org: Boot_ROM, ROM_header, SoC, Display/IO_Ports), and
**ares**'s code.

### Decided

The maintainer, 2026-12-10: the hardware's behaviour, and the least input lag. A console has no frames for its
buttons: the game reads them when it reads the keypad port, so where ares reads them (at a frame's
end, inside an instruction) isn't the hardware's either. The core reads them at the start of each
run, the soonest it has them, and ends each run as vblank begins, where games read them (entry 30).
Neither changes how the machine runs.

### Where the port isn't ares

29. **No boot ROM.** ares always runs one (its download ships them). arqPCKT runs none: the core can
    take one (wsLoad), untried, but no frontend offers it yet. It starts the game with what the boot
    ROM leaves when it hands over, from the WSdev wiki's Boot_ROM page: HW_FLAGS with the boot ROM
    locked out and the footer's ROM width and wait (footer byte 12, bits 2 and 3; ROM_header says
    these are HW_FLAGS bits 2 and 3), the LCD on, the CPU's registers, and on the Color and
    SwanCrystal DISP_MODE 0x0A, KEYPAD 0x40, the console EEPROM write-protected unless footer byte 9
    bit 7 says not to, and RAM 0xFE00-0xFFFF 0xFF. Without this, a cartridge on a 16-bit bus reads
    its own reset jump 8 bits at a time and never starts (as in ares with no boot ROM). Not done,
    because the wiki doesn't give them: the flags (the wiki has "$F082/$F086?"), the mono models'
    ports other than these, and the boot ROM's stub at RAM 0x0400 (the work RAM stays as power on
    leaves it, all 0). The Pocket Challenge V2 gets the mono hand-over. The check against ares gives
    ares this same start, through its own port handlers.
    Before it, unless Fast Boot is on, a boot ROM of arqPCKT's own (bios/ws.s, wsc.s) plays an opening;
    when it sets HW_FLAGS bit 0 the core powers on again into this same start.
30. **Where a run ends, and when the buttons are read.** ares's run ends at the frame's end, after
    vblank, inside the catch-up after the CPU's step in which the display gets there; it reads the
    buttons there, and does the rest (the display's next line, the sound's and the serial port's
    turns, the rest of the CPU's instruction or of the interrupt it was taking) in the next run.
    Games mostly read the buttons in vblank, so a press shows in the picture after next. arqPCKT's
    run ends when the display has drawn the picture's 144 lines, at line 144 as vblank begins, and
    shows the picture there: the same picture, a frame sooner, with the next run's buttons in before
    vblank. It finishes the instruction (or the interrupt, then goes on with the instruction in the
    next run without polling again, as ares does) and the catch-up, then stops, and reads the
    buttons at the start of the next run. The machine runs the same; only when the buttons change
    differs. The check against ares has its build of the port read the buttons at the frame's end,
    inside the instruction, where ares does, and then matches it on all 279 games. Read at the run's
    start, a press over the sets (one more, on top of the scripted ones) showed a frame sooner than
    with runs ending at the frame's end in 74 of the 101 games where it showed within 40 frames
    either way, on the same frame in 23, and later in 4 (runs the earlier presses had already sent
    different ways). With runs ending at the frame's end and the buttons read at their start, 19 of
    the 279 games had differed from ares: an instruction that read the keypad in the frame's last
    tail saw the earlier buttons.
31. **The real-time clock's calendar.** ares looks the month's length up by the month's BCD value
    (so each month gets the next one's length, and from October it reads past its table), and
    takes a leap year from the BCD year's low two bits (missing 12, 16 and the like, counting 10, 14
    and 18). The port takes the month and year as the numbers they are: a month that isn't one gets
    31 days, and a year divisible by 4 is a leap year (the chip's years are 2000-2099). The S-3511A
    datasheet would settle what the chip does with a month that isn't one; not read yet.
32. **Frames that never end.** With LCD_VTOTAL 255, ares's frame never ends (its line counter is 8
    bits, and the frame ends at 256 lines), so its run never returns. The port's run ends at each
    line 144, every 256 lines, with no new picture once one has been shown since the frame began.
33. **Interframe blending**, on by default in ares (a picture's setting there), isn't in the core.
34. **The Volume button** is on Select. ares's own frontend leaves it off.
108. **Which way up a game starts.** The picture turns with the LCD's orientation icons, as in ares. ares starts
    every game on its side, and a game that never sets an icon stays so. The port starts it the way up the
    footer says (byte 12, bit 0: the WSdev wiki's ROM_header has it as the starting orientation, which the
    boot ROM's splash follows), and an icon then turns it. The console itself turns nothing: the player does.
    ares keeps one button layout for both ways; upright, the port puts the right thumb's four on the face buttons (README).
35. **Saved since**: the console's EEPROM (owner name and settings) is kept between runs (Console
    Memory), and a WonderWitch cartridge's flash in its save.

### Where ares and other sources disagree

36. **Keypad rows**: with more than one row selected at once, ares gives the last one's buttons, not
    a mix of the rows. Unknown on hardware; the port does what ares does.
37. **DMA_CTRL**: ares writes the direction from bit 6 and reads it back at bit 0. The port does the
    same; unknown on hardware.
38. **SND_HYPER_CHAN_CTRL (0x6B) bit 4**: ares checks it in the read, where it can't be set, to reset
    the Hyper Voice channel, so the reset never happens; writing the bit does nothing either. The
    port leaves the dead check out. What writing bit 4 does on hardware is unknown here.

## The TLCS-900/H (Arqulators `cpu/tlcs900`, ported from ares)

`cpu/tlcs900` is ares's TLCS-900/H (ares-emu/ares 0aafd85, `ares/component/processor/tlcs900h`) in
C, for the Neo Geo Pocket and Pocket Color. It is checked against ares itself, built out of tree and
run in the same fuzzing machine (Arqulators' `tests/tlcs900fuzz.c`): over eight seeds of a million
instructions, on x86-64 and on AArch64, every register, memory access and clock is the same.

The source: **Toshiba**'s TLCS-900/H CPU manual (CPU900H, 2001-03-16): Appendix A's page for each
instruction, Appendix B's instruction lists (states and flags), Appendix C's code maps. Arqulators'
`tests/tlcs900test.c` checks each clock and flag against it, and each entry below at the core's, so
a change to the core shows.

Clocks are 2 a state (Toshiba: 1 state is 100 ns at 20 MHz). They are counted from an instruction's
start to the next one's, the 4-byte queue full before it, on a 16-bit bus whose every access takes 1
state, as ares's Neo Geo Pocket bus has it with no waits; a branch's count takes in the first fetch
where it lands.

The maintainer confirmed it on 2026-12-16: the core takes the V30MZ's rule (Decided above):
where Toshiba's manual is plain and ares differs, it follows Toshiba, each place marked "Not ares's"
in `tlcs900.inc`. That settles 41-43, 45-48, 50 and 51. Where what Toshiba's text takes in is itself
the question, it stays as ares until a hardware test: the queue's fetches in 39 and 40, the
interrupt's count in 44 (as the V30MZ's entry 9), and DAA's H in 49. Built with `TLCS_ARES`, the core
does what ares does in all of them, which is how it is still checked against ares (the fuzz's line
for that build is ares's).

### Where the tests agree with the core

- **Clocks**: 440 of the 465 forms and counts timed (every form in Appendix B, both counts of those
  that branch, the addressing modes, the shifts by 4, 8 and 16), all but entries 39, 40 and 44 (with
  `TLCS_ARES`, 427: all but 39-45).
- **Flags and results**: ADD ADC SUB SBC AND XOR OR CP (every byte pair, words and longs on edge and
  random values), INC and DEC (registers and memory), NEG, CPL, DAA after an addition, the eight
  rotates and shifts by #4 and by A, BIT, RES, SET, CHG, LDCF, ANDCF, ORCF, XORCF, STCF by #4, BS1F,
  BS1B, RCF, SCF, CCF, ZCF, CPI, CPD, LDI, LDD, LDIR, MUL, MULS, the divides' results, MULA, RLD,
  RRD, MINC, and the instructions Toshiba gives no flag changes: all but entry 49 (with `TLCS_ARES`,
  all but 46-51). Toshiba's
  undefined flags (H in a long's arithmetic, V in a long's logic and shifts, S and V after BIT and
  TSET, H after CCF and ZCF) aren't checked; the core gives 0 for them.

Where Toshiba says nothing, the core does what ares does: the codes Appendix C leaves blank
(undefined) and its two dummy codes, 01 and 04 ("do not use"), take the interrupt at vector
0xFFFF08, as SWI 2; a divide's register after V is set; a byte's BIT, LDCF and the like by a bit
number of 8 to 15.

### Clocks

39. **Instructions of 5 or 6 bytes**: LD R,#32 (Toshiba 10, the core 12), LD r,#32 (12, 14), LDAR
    (14, 16), the eight r,#32 operations (12, 14), LDX (16, 18). The queue holds 4 bytes; the core,
    as ares, fetches the rest from the emptied queue before the instruction's own clocks start, 2
    clocks a word, where Toshiba's counts have them fetched as it runs. Instructions of 4 bytes or
    fewer agree.
40. **Block repeats**: LDIR and LDDR, 7n + 1 states for n transfers (14n + 2 clocks); the core 18n +
    2, each transfer's 14 with its read and write on top, where Toshiba's 7 states take them in.
    CPIR, 6n + 1 (12n + 2); the core 16n + 2. CPDR the same; the core 16n + 4 (ares waits 2 more
    before it). LDI, LDD, CPI and CPD agree.
41. **Calls and returns** (now Toshiba's; "the core" below is the `TLCS_ARES` build),
    each 2 clocks over Toshiba: CALL #16 (18, 20), CALL #24 (20, 22), CALR (20, 22), CALL cc,mem
    taken (24, 26), RET (18, 20), RET cc taken (24, 26), RETD (22, 24), RETI (24, 26). PUSH and POP
    of a long and the jumps agree, so the 2 is neither the stack's long access nor the fetch where
    it lands.
42. **JP #24** (now Toshiba's; "the core" below is the `TLCS_ARES` build): Toshiba 12
    (6 states); the core 10, as JP #16 (ares waits 8 for both).
43. **POP r of a long** (now Toshiba's; "the core" below is the `TLCS_ARES` build):
    Toshiba 14, the core 16 (bytes and words agree). **STCF A,(mem)**: Toshiba 14, the core 16 (STCF
    #3,(mem) agrees). **MULA**: Toshiba 38, the core 42.
44. **Interrupts**: Toshiba 18 states (36 clocks) for an interrupt taken (push PC, push SR, set IFF
    and INTNEST, jump through the vector), and 19 (38) for SWI. The core waits 34, then pushes PC
    and SR (6), reads the vector (4) and fetches where it lands (2): 46 for both. As with the
    V30MZ's (entry 9), the question is what Toshiba's count takes in.

Over the same 146 games, Toshiba's clocks (41-43, 45) change every game's pictures and sound from the
BIOS's start on (frames 56 to 64), as the calls and returns take 2 clocks less.

45. **Micro DMA, a long's transfer** (now Toshiba's; "the core" below is the
    `TLCS_ARES` build): Toshiba 12 states (24 clocks); the core 20 (6, 2, the read's 4, 4, the
    write's 4). Bytes and words (16) and the counter mode (10) agree.

### Behaviour

46. **TSET** (now Toshiba's; "the core" below is the `TLCS_ARES` build): Toshiba sets
    Z to the bit inverted, as BIT does ("Z ← not r<#4>"); the core, as ares, to the bit itself.
    Every case differs.
47. **DIV and DIVS's V** (now Toshiba's; "the core" below is the `TLCS_ARES` build):
    Toshiba sets V for a divisor of 0 or a quotient too wide for the result's half. The core, as
    ares: DIV sets it only for a divisor of 0 (a quotient that doesn't fit is cut to the half, with
    V 0); DIVS for a divisor of 0 or a remainder below 0 (so -7 ÷ 2 sets it), and not for a quotient
    that doesn't fit. Of the 146 games, 18 read V after a divide and run differently with Toshiba's
    (four families: a submarine game, a tile-matching puzzle, a series of slot-machine games, a maze
    game); every frame compared shows the same screen in both, with a fade's timing, a few positions
    or a puzzle's shuffle differing. The other entries of this section change none of them.
48. **STCF A,r and STCF A,(mem)** (now Toshiba's; "the core" below is the `TLCS_ARES`
    build): Toshiba takes the bit's number from A's low 4 bits, and a byte's 8 to 15 leave it as it
    is. The core, as ares, takes A's low 6 bits and stores nothing when that's past the operand:
    with A 0x13, Toshiba stores bit 3, the core nothing. LDCF, ANDCF, ORCF and XORCF by A take the
    low 4 bits, as Toshiba.
49. **DAA's H after a subtraction**: Toshiba: "1 is set if a carry from bit 3 to bit 4 occurs as a
    result of the operation". Its table adjusts after a subtraction by adding FA or 9A, which
    carries from bit 3 for a low digit of 6 to F; the core, as ares, sets H when bit 4 changes, a
    borrow, which is 0 there (half of the subtraction rows' cases). Toshiba may mean the borrow;
    unknown on hardware. After an addition the two agree.
50. **MDEC1, MDEC2 and MDEC4** (now Toshiba's; "the core" below is the `TLCS_ARES`
    build): Toshiba: if r mod # is 0, r + (# - k), else r - k (# the power of two, k 1, 2 or 4). The
    core, as ares, wraps when r mod # is # - k instead: from the buffer's start it steps out below
    it, and from its last element it jumps past its end. MINC agrees (registers that are multiples
    of k; Toshiba's definition reaches the others too, untested).
51. **LDC to DMAM3 in bytes (control register 0x2E)** (now Toshiba's; "the core"
    below is the `TLCS_ARES` build): Toshiba's map has DMAM0-3 at 0x22, 0x26, 0x2A and 0x2E, each
    mode/counter register's byte +2. ares takes 0x2E as DMAM3's byte +3, which nothing uses, so a
    byte's LDC can neither set nor read micro DMA channel 3's mode. 0x22, 0x26 and 0x2A, and words
    and longs, agree.

## The Neo Geo Pocket machine (`src/ngp`, ported from ares)

`src/ngp` is ares's Neo Geo Pocket and Neo Geo Pocket Color (ares-emu/ares 0aafd85, `ares/ngp`, with
the T6W28 from `component/audio`) in C, on Arqulators' TLCS-900/H and Z80. ares's threads become
clocks kept the way its scheduler keeps them, so the parts take their turns in ares's order. The
console runs its own BIOS, which the frontend gives. It is checked against ares itself, built out of
tree and run headless with the same BIOS and the same buttons: the picture of every frame, the
CPU's RAM at the end of every frame, and the sound as one stream, sample by sample, after ares's
filter. That check builds the port with a copy of the Z80 that times HALT and NMI as ares does
(entry 52). Over the Neo Geo Pocket and Color folders of a test handheld's library (146 games: the
No-Intro sets with some fan translations and fixes), 3,000 frames each with scripted buttons, all 146
match ares in every frame's picture and in the sound as one stream, with the check's build of the port
taking the next run's buttons at the frame's end, setting the interrupt mask as ares does (entries
56 and 57), and built with `TLCS_ARES` and `NGP_ARES` (the TLCS-900/H's entries above, and 58). The CPU's RAM at a frame's end differs in about 3% of the frames: those where ares's run
ended inside an instruction the port finishes first (entry 56).

The sources: **ares**'s code, Toshiba's TMP95C061 data book for the CPU chip's registers (which
ares models, as the closest to the console's custom chip), and Toshiba's CPU900H manual.

### Where the port isn't ares

52. **The Z80's HALT and NMI.** The shared Z80 follows Zilog: a halted Z80 runs NOPs of 4 clocks and
    counts R up, and an NMI waits 5 clocks before its push. ares's halted Z80 waits 1 clock and
    leaves R alone, and its NMI pushes first. The machine uses the shared Z80; only the check against
    ares builds the port with ares's timing.
53. **Sound at 48 kHz.** The sound chip makes a sample every 32 clocks (192 kHz), which ares filters
    (a 20 Hz high-pass) and resamples to the host's rate. The core filters the same way and averages
    each 4 samples into one at 48 kHz.
54. **Samples in a frame.** The sound as one stream is ares's, sample by sample, but in the first
    few frames after the Z80 starts each frame can hold a few samples more or fewer than ares's
    (up to 12 either way): the sound chip is caught up when the Z80 or the CPU next touches it, as in
    ares, and the frame's end can fall on either side of that. The port's last run can end a sample
    later (entry 56).
55. **The button layout**: A and B on the frontend's B and A (the WonderSwan's layout), Option on
    Start, Power on Select. The core also presses Power for the player when the BIOS waits for it at
    start, as ares does.
56. **Where a run ends, and when the buttons are read.** ares's run ends at the frame's end, as the
    display gets to line 152, inside the CPU's step in which it does, and does the rest of that
    instruction (or of the interrupt it was taking) in the next run. arqPCKT's run ends there too, but
    finishes the instruction first, then reads the buttons at the start of the next run, the
    WonderSwan's way (entry 30 and its Decided note). A block instruction (LDIR, LDDR, CPIR, CPDR) can
    outlast a frame (a clear of 11 KiB does): it stops after the step in which the frame ends and goes
    on first thing in the next run, taking no interrupt before that, as ares's does (Arqulators'
    TLCS_PAUSE). The machine runs the same; only the RAM at a frame's end differs, in the frames where
    the finished instruction wrote. The check against ares has its build of the port take the next
    run's buttons at the frame's end, where ares's next run would have them.
57. **The interrupt mask on taking an interrupt** (under the V30MZ's rule, which the maintainer confirmed on
    2026-12-16). The TMP95C061 data book (3.3): the mask is set one
    higher than the accepted interrupt's level (7 stays 7). The port does that. ares sets it from the
    interrupt pending once the entry's pushes are done, so when another comes in during them (the
    display's vblank, in 40 of the 146 games), the mask gets the newcomer's level: with a level 5
    interrupt taken and a level 4 one arriving, ares's mask is 5, the port's 6. The check against ares
    has its build of the port do as ares does.

58. **CAP3 and CAP4 (0x44-0x47)** (as 57): the TMP95C061 data book's register map
    (Table 5) has CAP3L, CAP3H, CAP4L and CAP4H there, and the port reads them so. ares reads CAP3's
    low byte at 0x44 and 0x46, and CAP4's high byte at 0x45 and 0x47, so neither capture can be read
    whole. Built with `NGP_ARES`, the port reads them as ares does.

64. **Saves** (the maintainer, 2026-12-16: only what the game wrote, not the game). ares saves the whole flash, up
    to 4 MiB with the game in it. The core keeps what differs from the game as loaded, in NeoPop's flash
    file, which RACE writes as `<game>.ngf` and Mednafen as `<game>.flash`: a header, then blocks of
    a bus address, a length and the bytes. It writes `<game>.ngf` in the frontend's save folder two
    seconds after the game last wrote its flash, and at reset and unload; it reads that file at load,
    or Mednafen's if there is none. The lengths stay under 32 KiB and the blocks under 33, so NeoPop's
    16-bit lengths and RACE's limit of 35 blocks both read it. Over 146 games run 20,000 frames with
    scripted buttons, 71 wrote nothing that stayed, 60 kept under 5 KB, 13 up to 64 KB and two
    124 KB (erased blocks that held data in the dump). 22 save in the chip's 64 KiB blocks, not only
    in its top 64 KiB.
65. **States** carry the machine and the flash's differences from the game as loaded: runs of bytes,
    and erased runs without their bytes, in a fixed room of 256 KiB (most games use a few KB, the most 131 KB). ares's
    states carry none of the flash, so loading one leaves whatever the game wrote since; arqPCKT's put
    the flash back as it was, which run-ahead and netplay need (a netplay host's state gives the
    other player the same save). A state fails to save rather than lose bytes if a game ever writes
    more than the room holds; none of the 146 did. Checked over all 146: each state put the flash
    back byte for byte, and each save file, read on a fresh load, gave the same flash.
66. **The console's own memory** (the maintainer, 2026-12-16: kept, with an option to clear it). The CPU's 12 KiB
    of RAM and the Z80's 4, which ares keeps in its system folder, and the clock, in
    `<saves>/arqPCKT/ngp.console` or `ngpc.console`, read at load and written at unload and reset.
    With them the BIOS starts as a console switched back on and skips its language and clock setup.
    Not ares's: the clock isn't cleared at power on, and while the console is off it runs on by the
    wall clock's seconds, as the battery keeps it running (built with `NGP_ARES`, power on clears
    it as ares does). System > Console Memory set to Cleared starts each run and reset as a console
    whose battery ran out.
67. **Files smaller than a cartridge** go on the smallest one that holds them, the rest erased, as
    ares's loader (not its machine) does: one chip of 4, 8 or 16 Mbit, or 16 and then 4, 8 or 16.
    None of the 146 needs it. **Shorter dumps** (the maintainer, 2026-12-16: a table is fine where it puts right a
    wrong description of the hardware): four files in the set hold 4 Mbit of games whose cartridges are
    larger. The BIOS turns a game's block numbers into addresses from the chip's ID, read at start, so
    on a 4 Mbit chip their saves erase or write the game's own code, or go past the chip's end (an 8
    Mbit chip's block 8 is at 0x80000, where one of them then writes directly; on 4 Mbit it is at
    0x78000). A write past the end can't settle it as it happens, since the BIOS has already used the
    wrong size. So the core keeps a table of them, by CRC-32 and length, with their cartridges' sizes,
    and puts each on its own: two are ares's loader's (8 and 16 Mbit), the other two (8 Mbit each) the
    probe of every game's flash found.

### Where ares and other sources disagree

The port keeps each of these as ares has it: no manufacturer's text settles them, so each waits for
a hardware test or the maintainer.
59. **PA3**: ares writes PA3 only when PA2 is a port (PA2's mode, not PA3's).
60. **Timer 3's match in the 16-bit mode**: ares clears timer 3's counter there, but timer 0's
    (the lower one) in timers 0 and 1's. The TMP95C061 data book says timers 2 and 3 work as timers
    0 and 1 do, so one of ares's two is likely wrong.
61. **The real-time clock's month length** is looked up by the day's BCD value, not the month's.
62. **The real-time clock's year** never wraps from 99 to 0 (ares tests the ones digit against 0x99).
63. **The T6W28 at power on**: ares sets it up once, when the machine is made, and its power on
    leaves it as it was; a game started after a reset hears the chip as the last left it. Unknown on
    hardware.

106. **The open BIOS** (`bios/ngp.s`; `bios/README.md` has the sources of each call): its readings of what the
    documents leave open, each waiting for a game or the console's own BIOS to settle it:
    - INTLVSET on the Z80's interrupt keeps the vertical blank's level beside it. NgpCraft's notes measured the
      original writing 0 there, which would turn the vertical blank off;
    - GEMODESET's argument is 10 for the Color's display and 0 for the Neo Geo Pocket's;
    - CLOCKGEARSET's C goes back to full speed at the first button, and stays there;
    - an alarm is heard once;
    - the link's interrupts are at level 5, above the vertical blank's 4;
    - blocks past a chip's last 64 KiB's four are refused (the original is said to erase others).

## The Pokémon Mini (`src/pokemini`, written from its documents)

The S1C88 follows Epson's S1C88 Core CPU Manual (MF658-05a) in MODEL3's maximum mode. The machine follows
the Pokémon mini hardware wiki (pm-dev-docs). MAME's `cpu/minx` and `pokemini.cpp` are read only where the
documents say nothing. Where MAME differs from the manual, the core follows the manual.

### Decided from the manual, not as MAME has it

68. **Clocks**: the manual's bus cycles (4 states, 2 CLK each) for every instruction. MAME differs on 24:
    LD [hhll],rp, CP BR,#hh, DJR and JP [kk] (placeholders in MAME), XOR r,#nn, the CP [HL] forms,
    POP ALL and ALE, CARS GE taken, CALL, INT, RET, RETE, RETS, HALT and SLP. Taking an interrupt is 8
    bus cycles (MAME guesses 7).
69. **Decimal and unpack modes** (the D and U flags) for ADD, ADC, SUB, SBC and NEG, as the manual's
    section 2.2.5 describes. MAME has neither.
70. **Flags and results** as the manual gives them where MAME's differ:
    - NEG's V and C, MLT's flags, DIV's overflow (V set, HL kept);
    - SLA's and SRA's V, DJR's Z;
    - ADC and SBC BA/HL,#mmnn (CF 60-63), which MAME runs as compares;
    - UPCK;
    - signed dd and L displacements kept inside their page;
    - DEC SP as a 16-bit decrement.
71. **Interrupts**:
    - priority levels against I1 and I0;
    - CB unchanged by an interrupt;
    - one instruction with interrupts held off after NB or SC is written;
    - reset sets SC to C0 and NB and CB to 01.

### Open, each waiting for a hardware test

72. **An interrupt while NB and CB differ**: the wiki and MAME hold it off; the manual only holds it
    off for one instruction after NB is written. The core follows the manual.
73. **DIV by zero**: the manual traps to vector 0002; MAME's source notes that a real console freezes.
    The core traps.
74. **The PRC's hold on the CPU** while it draws (33 counter steps) and copies (11), from the wiki;
    MAME has none. Games' pace depends on it.
75. **When the PRC's interrupts ($03, $04) fire** within its counter, and its counter's range
    (0x01-0x41, drawing from 0x17, from the wiki; MAME 0x00-0x41 and 0x18).
76. **The clock between games** (settled by tracing the BIOS and games). At every start the BIOS
    clears the second counter (0x2008) and writes 0x2002 itself, so neither survives a cold start.
    Games mark the clock as set with 0x2002 bit 1, and keep their time base in the EEPROM's last ten
    bytes:
    - the counter's value (3 bytes);
    - the date and time then (6 bytes);
    - their sum (1 byte).

    A console woken from sleep keeps all three. So Console Memory: Kept puts them back when the BIOS
    hands over to the game (0x2102), with the counter run on by the wall clock. A game whose EEPROM is
    still blank formats it and so asks for the time once: by default each game keeps its own EEPROM, as
    other emulators do. Media and Saves > Pokemon Mini EEPROM: Shared keeps one for every game, as the
    console has, and then the clock set in one game holds in all. What waking from sleep does in the BIOS is unchecked.
77. **Key interrupts** on a press only (the wiki); MAME raises them again every counter step while a
    key is held.
78. **Timer details** where the wiki's tables are unclear, taken from MAME's bit layout: 0x2070 bits 0-1
    mute, 0x2071 bits 0-1 the volume, a timer's control bit 2 enable and bit 1 reset, 0x2019 bits 4-5
    the oscillators. A reset in the 16-bit mode loads all 16 bits (MAME loads the low byte).
79. **Not yet modelled**:
    - infrared (reads 0, no interrupt), removing the cartridge, and its interrupt;
    - a low battery;
    - the LCD's column-reverse mode;
    - the EEPROM's write time.

    Unknown registers 0x44-0x47, 0x50-0x55 and 0x62 read back what was written.
80. **The LCD's slow response** (ghosting) is our own model: each pixel moves halfway to the frame's
    value at each frame, and the picture shows it halfway through that move, so a pixel lit every other
    frame is a steady half grey. The panel's real response time and curve are unmeasured.
81. **The shock sensor** raises its interrupt (0x202A bit 6) when it closes and nothing when it opens; no
    register reads it (the wiki's table). Unchecked on hardware.
82. **The RAM a frontend sees** is 8 KiB: RAM, then the registers as read, then 0xFF, as other Pokémon
    Mini emulators give it, so achievement sets made with them read the same addresses.

107. **The open BIOS** (`bios/pokemini.s`): the battery's threshold (0x10) is 8, the contrast (call 26) shows at
    once, and a cold start's is 1F; pm-dev-docs doesn't say. Its call 2C also clears the LCD's memory.

## The frontend (`src/pckt.c`, `libretro/libretro.c`)

83. **LCD Ghosting on the WonderSwans and Neo Geo Pockets** shows each frame half and half with the last, as
    ares's interframe blending does: a model of the slow screens, not a measurement. The last frame is in
    the state, so run-ahead and states show what a plain run does.
84. **The Black-and-White Palette** maps the screen's greys from a dark to a light colour of our own choosing;
    the greys stay the console's.
85. **The WonderSwan boot ROMs** are found by MAME's sizes and CRCs (`wswan.zip`, `wscolor.zip`). No dump of the
    SwanCrystal's is in MAME, so `swancrystal_boot.rom` is taken by its name, size and No-Intro's CRC. MAME's
    WonderSwan and WonderSwan Color boot ROMs were tried on 26 games and a Bandai test program (14
    black-and-white, 13 Color): the logo shows and each starts, with run-ahead and states repeating. The
    SwanCrystal's, tried on the same 27 on a SwanCrystal, does the same. Without one the game starts at
    once. The Bandai test program shows an EEPROM dump and gives ERROR when Start is pressed, on every
    model; why is unknown (it may want hardware a retail console lacks).

## The Game Master (`src/gmaster`)

86. **The LCD controllers' start line** is honoured, as the SED1520 does: one game scrolls with it. MAME draws
    without it.
87. **The bus where nothing answers** (0x1000-0x3FFF) reads 0xFF; 0x4000-0x7FFF with no chip selected reads 0,
    as in MAME. Neither is measured.
88. **The CPU's half carry** comes from the adder (a carry out of bit 3). MAME's misses it when a carry in
    makes the low nibble wrap to its own value; the counter's overflow flag is one register, where MAME sets
    one and tests another. No game seen depends on either.
89. **The speaker** is averaged over each sample and passed through a DC blocker; its loudness is ours.

## The Game.com (`src/gamecom`)

90. **Everything is MAME's behaviour.** No manual for the SM8500 core or datasheet for the SM8521 has been
    found: the instructions, their timings, the registers, the DMA, the timers and the sound are as MAME's
    driver has them, MAME's own guesses included (its notes say the system may run slower than a real one,
    and that a timer that sets the DAC's pitch also runs some games' countdowns twice as fast). A hardware
    test would settle each.
91. **The overflow flag** of ADC, ADDW, ADCW, INC, DEC, INCW and DECW is the arithmetic one (a signed result
    out of range). MAME's formulas set it for other results. No game seen depends on it.
92. **DMA** runs at once, while the CPU waits in HALT, as in MAME; the real one takes time.
93. **The picture** is drawn whole at each vertical blank (MAME draws a column at a time), in five greys from
    MAME's palette; the Black-and-White Palette tints them like the other screens.
94. **Sound**: the two wavetable generators and the DAC, mixed as MAME mixes them, then through a DC blocker.
    The third generator (noise) isn't modelled, as in MAME.
95. **The touch screen** is a 13 by 10 grid of 16-pixel cells, as MAME's layout lays it out.
96. **The second cartridge slot** is always empty.

## The link cable (`libretro/link.c`, `src/link.h`)

97. **The WonderSwan's UART** follows the WSdev wiki: 8N1 at 9600 or 38400 baud, so a byte takes 10 bits
    (ares's stub counts 9, which changes when a game with nothing plugged in sees its byte sent). A byte
    reaches the other console as its stop bit ends; one arriving while the last is unread sets the
    overrun and is lost. Which byte a real console keeps on an overrun, and exactly when its flags change
    within a bit, are unmeasured. Nothing is known of the mono, Color and SwanCrystal differing.
98. **The Neo Geo Pocket's SIO0** is modelled only with a cable plugged in (ares's stub otherwise), as the
    BIOS's link calls set it: an 8-bit UART on the baud rate generator, whose input is taken as fc/4,
    fc/16, fc/64 or fc/256 of the CPU's 6.144 MHz (which gives the BIOS's BR0CR 05h 19200 baud), CTS0
    handshaking, and RTS on 0xB2 bit 0 crossed to the other's CTS0. A byte arrives at the middle of its
    stop bit, INTTX0 comes as its last bit starts (the TMP95C061 data book), and the receiver holds one
    byte more in its shift register before an overrun. Only that mode is modelled: the I/O interface
    mode, the 7- and 9-bit UARTs' wake-up, parity errors and the clock gear's effect on the baud rate
    aren't. A handshake line change takes 1,024 clocks to reach the other console, where the cable has
    none.
99. **Together's timing**: what one console sends reaches the other at the tick its last bit is in, the
    same every time; a Neo Geo Pocket takes it at that tick, looking at the cable every 512 clocks for what
    comes before its next look. A byte sent in the first moments of a frame that should reach a console
    still finishing the last frame comes at that console's next look instead (rare, and the same every
    time).
100. **Separate's timing**: Standard takes what comes when it next looks, keeping a burst as far apart as it
    was sent; Exact follows arqGBA's: the console that sent last leads and tells how far it has got every
    16 lookaheads, the other runs no further than that and takes what's sent at its tick; when the lead
    passes, the old leader moves its link clock back to meet what arrives, so only the leader's side of
    each exchange is late. Both sending at once, the host keeps the lead. A follower waits at most 60 ms
    in a frame, then runs on and lines up again with the leader when it next hears it. Measured with two
    consoles joined through a delaying socket at 60 fps: a Neo Geo Pocket game links with up to 4 ms each
    way and not at 8; a Pokémon Mini game's infrared doesn't link at all, its pulses being far shorter
    than a frame.
    The Neo Geo Pocket's Exact isn't this any more: in a two-player match both consoles send at once, and
    with one leading, the late bytes came in together and overran the receiver, or (spaced apart again)
    came at moments the game gave up on, and the match froze as its board appeared. Both now run a frame,
    swap what they sent, and run it again until each has run with just what the other sent (Arqulators'
    docs/LINK.md, "Exact at even intervals"). The match plays through at 0, 1, 4 and 8 ms each way, the
    same at 1, 4 and 8. Most frames take two runs; the most, 30, was as the match started. At 60 fps
    asked, a PC ran it at 60 to 4 ms each way and 54 at 8; an RG353M running both consoles at 60 to 2 ms
    and 57 at 4.
101. **The Pokémon Mini's infrared** (pm.c): the LED (port bit 1 driven high) lights the other's receiver
    256 CPU states later (the consoles look every 128); the receiver reads 1 on bit 0 while lit and not
    disabled (bit 5 driven high), and interrupts (0x0F) as its output rises, including when it's turned on
    under a lit LED. Its polarity, whether it sees its own LED, and bit 7 (which MAME reads as a mirror of
    bit 0 and pm-dev-docs as a second transmitter) are unmeasured; MAME models no link. One game's linked
    versus mode starts on both consoles.
