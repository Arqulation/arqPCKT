# Open questions

Where sources disagree, numbered. Each stays here until a manual, a datasheet or a hardware test
settles it; none is settled quietly. Emulators are not evidence (Arqulators' docs/STRUCTURE.md).

## The V30MZ (Arqulators `cpu/v30`, ported from ares)

The sources so far: ares's V30MZ (the port), the WSdev wiki's V30MZ pages (ws.nesdev.org, CC0), and
MAME's V30MZ, read for behaviour only. NEC's V30MZ manual and FluBBa's WonderSwan CPU and timing tests
are found but not yet fetched. Arqulators' `tests/v30test.c` checks each entry below against ares's
count, so a change to the core shows.

Clocks are counted from an instruction's start to the next one's, with the queue full before it and
refilled after a branch to an even address, on a 16-bit bus of 1 clock.

1. **Opcode 0x82** (group 1 on a byte, with a sign-extended byte immediate). ares hands the byte ALU
   the immediate sign-extended to 16 bits, so the carry of ADD, ADC, SUB, SBB and CMP comes out set for
   any immediate from 0x80 up. MAME masks it to 8 bits, so 0x82 acts as 0x80. The wiki doesn't list
   0x82. The port keeps ares's; ares's looks like a bug.
2. **MOV m16,sreg**: the wiki 3 clocks, ares 2.
3. **POP r16 as 8F /0**: the wiki 1, ares 2 (the 58+r form is 1 in both).
4. **POPA**: the wiki 8, ares 9.
5. **ENTER**: with a level of 1, the wiki 14 and ares 15; with 2, the wiki 23 (15 + 4 × 2) and ares
   20; with 3, the wiki 27 and ares 24. With 0 both give 8.
6. **LEAVE**: the wiki 2, ares 3.
7. **Jumps and calls**: JMP r16 the wiki 4, ares 5; JMP m16 5 and 6; JMP m16:16 10 and 12; CALL rel16
   5 and 4; CALL ptr16:16 10 and 9. (JMP rel8 and rel16, JMP ptr16:16, the conditional jumps, CALL r16,
   m16 and m16:16, and the returns agree.)
8. **LOOP, LOOPE, LOOPNE not taken**: the wiki 2, 3 and 3, ares 1, 2 and 2. Taken, they agree.
9. **INT 3, INT imm8, INTO taken**: the wiki 9, 10 and 13, ares 40, 41 and 44 (its interrupt waits
   32 clocks before reading the vector). The widest difference here.
10. **BOUND (CHKIND) in range**: the wiki 13, ares 14.
11. **IN and OUT through DW**: the wiki 5, ares 6. Through an immediate port both give 7. (The wiki
    marks all its IN and OUT counts as differing from NEC's datasheet.)
12. **The coprocessor escapes (D8-DF)**: both do nothing, but ares takes them as one byte, where the
    8086 family's have a ModRM byte; the wiki doesn't say.
