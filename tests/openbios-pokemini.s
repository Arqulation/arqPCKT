; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; A Pokemon mini program that makes each of the BIOS's calls and waits, after each, for tests/openbiostest.c to
; look at the machine: it leaves the step at STEP and the registers at GOT, and goes on once ACK is the step.

.equ STEP	0x1f00
.equ ACK	0x1f01
.equ GOT	0x1f02		; BA HL IX IY, then SC, BR, EP
.equ KEYS	0x1f10		; how often each interrupt came: the power key, A, 32 Hz, the PRC's copy
.equ BOOTS	0x1f20		; how often this has been started

	.org 0x2100
	.db "MN"
	ld nb, #0
	jrl main
	.fill 0x2108 - $, 0xff
	carl count3
	rete
	.fill 0x2138 - $, 0xff
	carl count2
	rete
	.fill 0x215c - $, 0xff
	carl count0
	rete
	.fill 0x2186 - $, 0xff
	carl count1
	rete
	.fill 0x21a4 - $, 0xff
	.db "NINTENDO", "TEST", "OPEN BIOS   ", "2P"
	.fill 0x21d0 - $, 0

count0:
	push ale
	ld hl, #KEYS
	jrs count
count1:
	push ale
	ld hl, #KEYS + 1
	jrs count
count2:
	push ale
	ld hl, #KEYS + 2
	jrs count
count3:
	push ale
	ld hl, #KEYS + 3
count:
	ld ep, #0
	inc [hl]
	ld br, #0x20
	ld [br:0x27], #0xff
	ld [br:0x28], #0xff
	ld [br:0x29], #0xff
	pop ale
	ret

; The registers kept, the step in the two bytes after the call told, and its answer waited for
told:
	push sc
	push ep
	push br
	push ba
	ld ep, #0
	ld [GOT], ba
	ld [GOT + 2], hl
	ld [GOT + 4], ix
	ld [GOT + 6], iy
	ld ba, [sp+2]				; BR and EP, then SC above them
	ld [GOT + 9], ba
	ld ba, [sp+4]
	ld [GOT + 8], a
	ld a, [STEP]
	inc a
	ld [STEP], a
	ld b, a
.wait:
	ld a, [ACK]
	cp a, b
	jrs nz, .wait
	pop ba
	pop br
	pop ep
	pop sc
	ret

main:
	ld sp, #0x1f00
	ld [GOT], ba				; 1: as the BIOS left it
	ld a, [BOOTS]
	inc a
	ld [BOOTS], a
	carl told
	; the interrupts of the A and power keys, the 32 Hz timer and the PRC on
	ld br, #0x20
	ld [br:0x20], #0x80
	ld [br:0x21], #0xb8
	ld [br:0x23], #0x80
	ld [br:0x24], #0x20
	ld [br:0x25], #0x81
	ld [br:0x40], #0x01
	ld [br:0x80], #0x08
	ld sc, #0
	ld br, #0x55				; what a call must leave alone
	ld ep, #0x12
	ld hl, #0x3456
	ld ix, #0x789a
	ld iy, #0xbcde
	ld ba, #0xa52c
	int [0x26*2]				; 2: the contrast 2c
	carl told
	ld a, #0x11
	int [0x2a*2]				; 3: 11 for now
	carl told
	int [0x29*2]				; 4: still 2c
	carl told
	int [0x28*2]				; 5: and shown again
	carl told
	ld a, #0xff
	and sc, #0xfe
	int [0x27*2]				; 6: one up
	carl told
	or sc, #0x01
	int [0x27*2]				; 7: one down
	carl told
	ld a, #0x3f
	int [0x26*2]
	and sc, #0xfe
	int [0x27*2]				; 8: no further up
	carl told
	ld a, #0x00
	int [0x26*2]
	or sc, #0x01
	int [0x27*2]				; 9: no further down
	carl told
	ld a, #0x1f
	int [0x26*2]
	int [0x2d*2]				; 10: off
	carl told
	int [0x2b*2]				; 11: on
	carl told
	int [0x2c*2]				; 12: set up again
	carl told
	int [0x3d*2]				; 13: a cartridge is in: Z clear
	carl told
	int [0x41*2]				; 14: with one game: Z set
	carl told
	ld a, #0x05
	int [0x3f*2]				; 15: the PRC's rate
	carl told
	ld a, #0xaa
	int [0x40*2]				; 16: read back
	carl told
	int [0x2e*2]				; 17: the RAM vector's bits
	carl told
	int [0x2f*2]				; 18: off
	carl told
	int [0x30*2]				; 19: the interrupt for the cartridge taken out, off
	carl told
	int [0x31*2]				; 20: on
	carl told
	int [0x37*2]				; 21: off
	carl told
	int [0x3b*2]				; 22: the cartridge's power
	carl told
	int [0x3c*2]				; 23
	carl told
	ld ix, #same
	int [0x3e*2]				; 24: 5a is at byte
	carl told
	ld ix, #differs
	int [0x3e*2]				; 25: a5 isn't
	carl told
	ld ix, #calls
	int [0x3e*2]				; 26: `called` run, with Z of the comparison
	carl told
	ld iy, #0x1f30
	ld b, #10
	int [0x4c*2]				; 27: 2 and then 0 at IY
	carl told
	int [0x23*2]				; 28: until an interrupt
	carl told
	int [0x22*2]				; 29: the same with the display off
	carl told
	ld ba, #0x1234
	int [0x21*2]				; 30: off until the power key
	carl told
	int [0x24*2]				; 31: off, and the program from its start
	.db 0xf1, 0x00

called:
	pop sc
	jrs z, .was
	ld a, #0x66
	rete
.was:
	ld a, #0x77
	rete

byte:
	.db 0x5a
same:
	.db 0
	.db 0x40, 0x1f, 0, byte & 0xff, byte >> 8, 0, 0x5a, 0, 0, 0
differs:
	.db 0
	.db 0x41, 0x1f, 0, byte & 0xff, byte >> 8, 0, 0xa5, 0, 0, 0
calls:
	.db 1
	.db 0x42, 0x1f, 0, byte & 0xff, byte >> 8, 0, 0x5a, called & 0xff, called >> 8, 0
