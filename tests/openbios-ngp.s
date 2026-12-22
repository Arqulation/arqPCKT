; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; A Neo Geo Pocket program that makes the BIOS's calls and leaves what came of each in RAM from 4000 on, for
; tests/openbiostest.c to look at. DONE says how far it is.

.equ BOOTED	0x5f00		; how often it was started
.equ DONE	0x5f01
.equ BLANKS	0x5f02		; how often each interrupt came
.equ TIMERS	0x5f04
.equ ALARMS	0x5f06
.equ KEEP	0x5f08
.equ PAGE	0x5000

	.org 0x200000
	.db "COPYRIGHT BY SNK CORPORATION"
	.dl program
	.dw 0x1234
	.db 0x01, 0x10
	.db "OPEN BIOS   "
	.fill 16, 0

program:
	push sr							; 4000: SR and XSP as they were
	pop wa
	ld (0x4000),wa
	ld (0x4004),xsp
	ld xhl,0x6f80					; 4010: the system's own bytes
	ld xde,0x4010
	ld bc,32
	ldir
	ld wa,(0x6c58)
	ld (0x4030),wa
	ld wa,(0x8004)
	ld (0x4032),wa
	ld a,(0x87e2)
	ld (0x4034),a
	inc.b 1,(BOOTED)
	cp.b (BOOTED),1
	jrl nz,again

	ld xwa,blank
	ld (0x6fcc),xwa
	ld xwa,timer
	ld (0x6fd4),xwa
	ld xwa,alarm
	ld (0x6fc8),xwa
	ld.b (0x8004),160
	ld.b (0x8005),152
	ei 0
	ld.b (DONE),1

	; The clock, by swi 1 and by the table
	ld rw3,2
	ld xhl3,0x4040
	swi 1
	ld (0x4047),a
	ldf 3
	ld w,2
	ld xhl,0x4048
	calr table
	ld (0x404f),a
	ldf 0

	; What a call must leave alone
	ld xwa,0x01020304
	ld xbc,0x11121314
	ld xde,0x21222324
	ld xhl,0x31323334
	ld xix,0x41424344
	ld xiy,0x51525354
	ld xiz,0x61626364
	ld a3,0x12						; the font, letters in colour 2 around 1
	ld rw3,5
	swi 1
	ld (0x4050),xwa
	ld (0x4054),xbc
	ld (0x4058),xde
	ld (0x405c),xhl
	ld (0x4060),xix
	ld (0x4064),xiy
	ld (0x4068),xiz
	ld xhl,0xa410					; the letter A's tile
	ld xde,0x4070
	ld bc,16
	ldir

	; The clock gear, and back to full speed at a button
	ld b3,3
	ld c3,1
	ld rw3,1
	swi 1
	ld a,(0x80)
	ld (0x4080),a
	ld.b (DONE),2
.button:
	calr feed
	cp.b (0x80),0
	jr nz,.button

	; Timer 0 on the prescaler's slowest clock, at level 3; the Z80's level changed beside the vertical blank's
	ld.b (0x22),0x04
	ld.b (0x24),0x03
	ld b3,3
	ld c3,2
	ld rw3,4
	swi 1
	ld b3,9							; (5 is the most)
	ld c3,1
	ld rw3,4
	swi 1
	ld wa,(0x6c24)
	ld (0x4082),wa
	ld wa,(0x6c27)
	ld (0x4084),wa
	ld.b (0x20),0x81
	ld bc,(BLANKS)
	add bc,10
.blanks:
	calr feed
	cp bc,(BLANKS)
	jr nz,.blanks
	ld.b (0x20),0x80

	; An alarm for this very minute, whatever the day and hour
	ld a,(0x95)
	ld c3,a
	ld b3,0xff
	ld qc3,0xff
	ld rw3,9
	swi 1
	ld a,a3
	ld (0x4086),a
.alarm:
	calr feed
	cp.w (ALARMS),0
	jr z,.alarm

	; The flash: a page written to block 9 (7a000 on a chip of 4 Mbit), read, and erased
	ld xhl,PAGE
	ld a,0
.fill:
	ld (xhl+),a
	add a,3
	cp hl,PAGE + 0x100
	jr nz,.fill
	ld a3,0
	ld bc3,1
	ld xhl3,PAGE
	ld xde3,0x7a100
	ld rw3,6
	swi 1
	ld a,a3
	ld (0x4090),a
	ld xhl,0x27a0fe
	ld xde,0x40a0
	ld bc,8
	ldir
	ld a,(0x27a1ff)
	ld (0x4091),a
	ld a3,0
	ld b3,11						; no such block
	ld rw3,8
	swi 1
	ld a,a3
	ld (0x4092),a
	ld a3,1							; no such chip
	ld b3,0
	ld rw3,8
	swi 1
	ld a,a3
	ld (0x4093),a
	ld wa,(0x27a102)
	ld (0x4094),wa
	ld a3,0
	ld b3,9
	ld rw3,8
	swi 1
	ld a,a3
	ld (0x4096),a
	ld wa,(0x27a102)
	ld (0x4098),wa

	; The display's two ways
	ld a3,0
	ld rw3,14
	swi 1
	ld a,(0x87e2)
	ld (0x409a),a
	ld a3,0x10
	ld rw3,14
	swi 1
	ld a,(0x87e2)
	ld (0x409b),a

	; The link, with nothing on it: 64 bytes fit
	ldf 3
	ld w,0x10
	calr table
	ld b,65
.create:
	push b
	ld w,0x13
	calr table
	pop b
	djnz b,.create
	ld (0x40b0),a
	ld w,0x17
	calr table
	ld (0x40b2),wa
	ld w,0x14
	calr table
	ld (0x40b4),a
	ld w,0x18
	calr table
	ld (0x40b6),wa
	ldf 0

	ld wa,(TIMERS)
	ld (0x40b8),wa
	; The power button, then switched off, to be resumed
	ld.b (DONE),3
.power:
	calr feed
	bit 7,(0x6f85)
	jr z,.power
	or.b (0x6f86),0x80
	ld.b (DONE),4
	ld rw3,0
	swi 1

again:								; the second start, resumed; the third, a program that doesn't listen
	ei 0
	ld.b (DONE),5
	cp.b (BOOTED),2
	jr nz,.hang
.forever:
	calr feed
	jr .forever
.hang:
	jr .hang						; the watchdog's

feed:
	ld.b (0x6f),0x4e
	ret

table:
	push xix
	push wa
	ld a,w
	extz wa
	sla 2,wa
	ld xix,0xfffe00
	ld xix,(xix+wa)
	pop wa
	call (xix)
	pop xix
	ret

blank:
	inc.w 1,(BLANKS)
	reti
timer:
	inc.w 1,(TIMERS)
	reti
alarm:
	inc.w 1,(ALARMS)
	reti
