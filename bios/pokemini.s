; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; arqPCKT's open BIOS for the Pokemon mini: 4 KiB at 000000, written from pm-dev-docs' pages on the hardware
; (PM_Bios's list of the calls, PM_Registers, PM_IRQs, PM_Cartridge, LCD_Controller, PM_Second_Counter,
; PM_I_O_Port) and Epson's S1C88 manual. No original BIOS, nor any listing of one, was read for it. What the pages
; leave open is marked "our reading", and listed in bios/README.md.

.equ REG	0x20		; BR for the registers at 0x2000: [br:XX]
.equ SYS_CTRL1	0x00	; bits 7-2 the contrast, 1 the cartridge's lines on, 0 the LCD's
.equ KEY_PAD	0x52
.equ SYS_CTRL2	0x01	; bit 7 RAM vector, 6 abort, 5 cartridge interrupts on, 3 a multi-game cartridge
.equ SYS_CTRL3	0x02	; bit 7 the cartridge powered, 6 wanted powered, 5 suspended, 1 a game has set the clock
.equ SEC_CTRL	0x08	; the second counter: bit 0 runs, bit 1 resets
.equ SYS_BATT	0x10
.equ TMR1_SCALE	0x18
.equ TMR_OSC	0x19
.equ TMR2_SCALE	0x1a
.equ TMR3_SCALE	0x1c
.equ IRQ_PRI1	0x20
.equ IRQ_PRI2	0x21	; bits 5-4 the cartridge's, 3-2 the keys'
.equ IRQ_PRI3	0x22
.equ IRQ_ENA1	0x23
.equ IRQ_ENA2	0x24	; bit 1 the cartridge taken out
.equ IRQ_ENA3	0x25	; bit 7 the power key
.equ IRQ_ENA4	0x26
.equ IRQ_ACT1	0x27
.equ IRQ_ACT2	0x28
.equ IRQ_ACT3	0x29
.equ IRQ_ACT4	0x2a
.equ TMR1_CTRL	0x30	; the low half's; the high half's is one on, timer 2's 8 on
.equ TMR256	0x40		; bit 0 runs, bit 1 resets
.equ TMR3_CTRL	0x48
.equ CART_BUS	0x53	; bit 1 low: a cartridge is in
.equ IO_DIR	0x60		; bit 5 the infrared receiver's disable, 4 the rumble, 1 the infrared LED
.equ IO_DATA	0x61
.equ AUD_VOL	0x71
.equ PRC_MODE	0x80
.equ PRC_RATE	0x81	; bits 3-1 the rate
.equ LCD_CTRL	0xfe
.equ LCD_DATA	0xff

.equ GAME	0x2102		; the cartridge's start, then its interrupts, 6 bytes each
.equ CONTRAST	0x1f	; at a cold start: the middle

; ---- The vectors: a word each, the routine's address. The hardware's interrupts go straight to the cartridge's
; own places for them (PM_Cartridge), each of which sets its bank and jumps: the CPU has pushed all there is to
; keep, and the cartridge's routine ends in RETE.

	.org 0x0000
	.dw coldStart, warmStart, warmStart			; 00 reset, 01 division by zero, 02 NMI
	.dw GAME + 6*1, GAME + 6*2					; 03 the picture copied, 04 the PRC's frame
	.dw GAME + 6*3, GAME + 6*4					; 05, 06 timer 2
	.dw GAME + 6*5, GAME + 6*6					; 07, 08 timer 1
	.dw GAME + 6*7, GAME + 6*8					; 09, 0a timer 3, its pivot
	.dw GAME + 6*9, GAME + 6*10					; 0b 32 Hz, 0c 8 Hz
	.dw GAME + 6*11, GAME + 6*12				; 0d 2 Hz, 0e 1 Hz
	.dw GAME + 6*13, GAME + 6*14				; 0f infrared, 10 the shock sensor
	.dw nothing, nothing						; 11, 12 unused
	.dw ejected, GAME + 6*26					; 13 the cartridge taken out, 14 the cartridge's own
	.dw powerKey								; 15
	.dw GAME + 6*16, GAME + 6*17				; 16 right, 17 left
	.dw GAME + 6*18, GAME + 6*19				; 18 down, 19 up
	.dw GAME + 6*20, GAME + 6*21				; 1a C, 1b B
	.dw GAME + 6*22								; 1c A
	.dw GAME + 6*23, GAME + 6*24, GAME + 6*25	; 1d, 1e, 1f unknown

	; The calls: INT [2 * number]
	.dw 0xfff1									; 20 the program's own, at the top of its bank
	.dw suspend, sleepDark, sleepLit, shutdown	; 21-24
	.dw nothing									; 25 about the cartridge taken out: unknown
	.dw contrastSet, contrastStep, contrastApply, contrastGet, contrastShow	; 26-2a
	.dw lcdOn, lcdStart, lcdOff					; 2b-2d
	.dw ramVectorOn, ramVectorOff				; 2e, 2f
	.dw ejectOff, ejectOn						; 30, 31
	.dw nothing, nothing, nothing, nothing		; 32-35 unknown, a development card's
	.dw nothing, ejectOff, nothing				; 36 unknown, 37, 38 unknown
	.dw nothing, nothing						; 39, 3a said to change the CPU's speed: unknown
	.dw cartOff, cartOn, cartIn, probe			; 3b-3e
	.dw rateSet, rateGet, multiCart				; 3f-41
	.dw nothing, nothing, nothing, nothing, nothing	; 42-4b a development card's flash
	.dw nothing, nothing, nothing, nothing, nothing
	.dw infraredPulse							; 4c
	.dw nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing
	.dw nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing
	.dw nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing, nothing	; 4d-7f no calls

; ---- Starting

coldStart:						; the batteries just in: nothing is remembered
	ld sp, #0x2000
	ld br, #REG
	ld ep, #0
	ld xp, #0
	ld yp, #0
	carl intro
	ld [br:SYS_CTRL1], #CONTRAST*4 + 3
	ld [br:SYS_CTRL3], #0
	ld [br:SEC_CTRL], #2		; the second counter from 0, and running from now on
	ld [br:SEC_CTRL], #1
	jrs start

warmStart:						; after a shutdown: the counter, the contrast and "the clock is set" stay
	or sc, #0xc0
	and sc, #0xcf				; (a program may have left the CPU in decimal)
	ld sp, #0x2000
	ld br, #REG
	ld ep, #0
	or [br:SYS_CTRL1], #3
	and [br:SYS_CTRL3], #0x02

start:
	ld xp, #0
	ld yp, #0
	carl quiet
	bit [br:CART_BUS], #0x02
	jrl nz, off					; no cartridge: wait, switched off, for the power key
	ld [br:SYS_CTRL2], #0x20	; its interrupts reach the CPU
	or [br:SYS_CTRL3], #0xc0	; it's powered
	ld [br:SYS_BATT], #0x08		; the battery's threshold, in the middle: our reading
	ld [br:PRC_RATE], #0x07		; a picture each 12 frames of the panel, until the game says
	ld [br:IRQ_PRI2], #0x30
	ld [br:IRQ_ENA2], #0x02		; the cartridge taken out: the BIOS's own interrupt
	carl lcdSetUp
	ld a, #0xaf					; the display on
	ld [br:LCD_CTRL], a
	ld hl, #0
	ld ix, #0
	ld iy, #0
	ld a, #0xff
	ld b, [br:KEY_PAD]			; the keys held, a 0 each: programs built with PokeMini's library keep it
	ld nb, #0x01
	jrl GAME

; Everything that runs, stopped, and every interrupt off and forgotten
quiet:
	ld a, #0
	ld [br:PRC_MODE], a
	ld [br:TMR1_SCALE], a
	ld [br:TMR2_SCALE], a
	ld [br:TMR3_SCALE], a
	ld [br:TMR_OSC], a
	ld [br:TMR1_CTRL], a
	ld [br:TMR1_CTRL + 1], a
	ld [br:TMR1_CTRL + 8], a
	ld [br:TMR1_CTRL + 9], a
	ld [br:TMR3_CTRL], a
	ld [br:TMR3_CTRL + 1], a
	ld [br:AUD_VOL], a
	ld [br:IRQ_PRI1], a
	ld [br:IRQ_PRI2], a
	ld [br:IRQ_PRI3], a
	ld [br:IRQ_ENA1], a
	ld [br:IRQ_ENA2], a
	ld [br:IRQ_ENA3], a
	ld [br:IRQ_ENA4], a
	ld [br:TMR256], #2
	ld [br:TMR256], a
	ld a, #0xff
	ld [br:IRQ_ACT1], a
	ld [br:IRQ_ACT2], a
	ld [br:IRQ_ACT3], a
	ld [br:IRQ_ACT4], a
	ld [br:IO_DATA], #0x20		; the infrared receiver off, its LED dark, the motor still; the EEPROM's
	ld [br:IO_DIR], #0x32		; two lines let go
	ret

; ---- The LCD controller (LCD_Controller): a command to 20FE, a byte of picture to 20FF

lcdSetUp:						; its settings, the contrast, and its memory cleared
	ld hl, #lcdSettings
	ld b, #lcdSettingsEnd - lcdSettings
.setting:
	ld a, [hl]
	ld [br:LCD_CTRL], a
	inc hl
	djr nz, .setting
	carl contrastOut
	ld l, #0xb0					; pages 0-8
.page:
	ld [br:LCD_CTRL], l
	ld [br:LCD_CTRL], #0x00		; from column 0
	ld [br:LCD_CTRL], #0x10
	ld b, #132
.column:
	ld [br:LCD_DATA], #0
	djr nz, .column
	inc l
	ld a, l
	cp a, #0xb9
	jrs nz, .page
	ld [br:LCD_CTRL], #0xb0		; back at the start
	ld [br:LCD_CTRL], #0x00
	ld [br:LCD_CTRL], #0x10
	ret

lcdSettings:
	.db 0xe2, 0xee				; reset; plain writes
	.db 0xae					; the display off
	.db 0xa0, 0xc0				; columns and rows the usual way round
	.db 0xa2, 0xa4, 0xa6, 0x40	; the usual voltage, not all on, not inverted, from line 0
lcdSettingsEnd:

contrastOut:					; the contrast kept in SYS_CTRL1, shown
	ld a, [br:SYS_CTRL1]
	srl a
	srl a
contrastA:						; A shown
	ld [br:LCD_CTRL], #0x81
	ld [br:LCD_CTRL], a
	ret

; ---- The calls. Each keeps every register but those it answers in; SC is on the stack, for RETE. BR and EP are
; the program's, so each sets its own.

nothing:
	rete

contrastSet:					; 26: A the contrast, 0-3F, kept, and shown at once (our reading)
	push ba
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and sc, #0xcf
	and a, #0x3f
	sll a
	sll a
	and [br:SYS_CTRL1], #0x03
	or a, [br:SYS_CTRL1]
	ld [br:SYS_CTRL1], a
.out:
	carl contrastOut
	pop ep
	pop br
	pop ba
	rete

contrastApply:					; 28
	push ba
	push br
	push ep
	ld ep, #0
	ld br, #REG
	jrs contrastSet.out

contrastStep:					; 27: Z clear one darker, Z set one lighter; A 0, or FF at the end of the range
	push br
	push ep
	ld ep, #0
	ld br, #REG
	jrs z, .lighter
	and sc, #0xcf
	ld a, [br:SYS_CTRL1]
	cp a, #0xfc
	jrs nc, .end
	add a, #4
	jrs .keep
.lighter:
	and sc, #0xcf
	ld a, [br:SYS_CTRL1]
	cp a, #4
	jrs c, .end
	sub a, #4
.keep:
	ld [br:SYS_CTRL1], a
	carl contrastOut
	ld a, #0
	jrs .done
.end:
	ld a, #0xff
.done:
	pop ep
	pop br
	rete

contrastGet:					; 29: A the contrast kept
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld a, [br:SYS_CTRL1]
	srl a
	srl a
	pop ep
	pop br
	rete

contrastShow:					; 2a: A the contrast shown, the one kept left as it was. The PRC is taken off the
								; panel while it's told (PRC_MODE bit 3 cleared, then put back). Answers B the
								; contrast asked for, and A 80 with Z clear when the PRC had been copying, else
								; A 81 with Z set (as games find it on the console)
	push hl
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld b, a
	ld a, [br:PRC_MODE]
	ld h, a
	and a, #0xf7
	ld [br:PRC_MODE], a
	ld a, b
	and a, #0x3f
	carl contrastA
	ld a, h
	and a, #0x08
	jrs z, .wasOff
	ld a, h
	ld [br:PRC_MODE], a
	pop ep
	pop br
	push ba						; Z clear in the SC that RETE takes (under HL and BA)
	ld ba, [sp+4]
	and a, #0xfe
	ld [sp+4], ba
	pop ba
	ld a, #0x80
	pop hl
	rete
.wasOff:
	pop ep
	pop br
	push ba						; Z set
	ld ba, [sp+4]
	or a, #0x01
	ld [sp+4], ba
	pop ba
	ld a, #0x81
	pop hl
	rete

lcdOn:							; 2b
	push br
	push ep
	ld ep, #0
	ld br, #REG
	or [br:SYS_CTRL1], #0x01
	ld [br:LCD_CTRL], #0xaf
	pop ep
	pop br
	rete

lcdOff:							; 2d
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld [br:LCD_CTRL], #0xae
	pop ep
	pop br
	rete

lcdStart:						; 2c: as at the start, the display on
	push ba
	push hl
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and sc, #0xcf
	or [br:SYS_CTRL1], #0x01
	carl lcdSetUp
	ld [br:LCD_CTRL], #0xaf
	pop ep
	pop br
	pop hl
	pop ba
	rete

ramVectorOn:					; 2e: the bits set; where such a vector would be, no page says
	push br
	push ep
	ld ep, #0
	ld br, #REG
	bit [br:SYS_CTRL2], #0x80
	jrs nz, .already
	or [br:SYS_CTRL2], #0xc0
.already:
	pop ep
	pop br
	rete

ramVectorOff:					; 2f
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and [br:SYS_CTRL2], #0x3f
	pop ep
	pop br
	rete

ejectOff:						; 30, 37: the interrupt for the cartridge taken out, off
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and [br:IRQ_ENA2], #0xfd
	pop ep
	pop br
	rete

ejectOn:						; 31: and on, what came before forgotten
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld [br:IRQ_ACT2], #0x02
	or [br:IRQ_ENA2], #0x02
	pop ep
	pop br
	rete

cartOff:						; 3b: only the state kept: the program is on the cartridge
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and [br:SYS_CTRL1], #0xfd
	and [br:SYS_CTRL3], #0x7f
	pop ep
	pop br
	rete

cartOn:							; 3c
	push br
	push ep
	ld ep, #0
	ld br, #REG
	or [br:SYS_CTRL1], #0x02
	or [br:SYS_CTRL3], #0x80
	pop ep
	pop br
	rete

; These answer in Z, so SC goes back changed: taken off the stack by itself, with the rest left to RET
cartIn:							; 3d: Z clear with a cartridge in
	push br
	push ep
	ld ep, #0
	ld br, #REG
	bit [br:CART_BUS], #0x02
	jrs nz, answerZ
answerNZ:
	pop ep
	pop br
	pop sc
	and sc, #0xfe
	ret
answerZ:
	pop ep
	pop br
	pop sc
	or sc, #0x01
	ret

multiCart:						; 41: Z set on a cartridge of one game
	push br
	push ep
	ld ep, #0
	ld br, #REG
	bit [br:SYS_CTRL2], #0x08
	jrs z, answerZ
	jrs answerNZ

rateSet:						; 3f: A the PRC's rate, 0-7, into PRC_RATE bits 3-1, its other bits kept (first
								; cleared, then set, as on the console). Answers A the rate as written there
	push hl
	push br
	push ep
	ld ep, #0
	ld br, #REG
	and a, #0x07
	sll a
	ld l, a
	ld a, [br:PRC_RATE]
	and a, #0xf1
	ld [br:PRC_RATE], a
	ld h, b
	ld b, l
	or a, b
	ld b, h
	ld [br:PRC_RATE], a
	ld a, l
	pop ep
	pop br
	pop hl
	rete

rateGet:						; 40: A the PRC's rate
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld a, [br:PRC_RATE]
	srl a
	and a, #0x07
	pop ep
	pop br
	rete

; 3e: IX at a type, an address FF is written to, an address read, the value looked for there and a routine, the
; addresses 3 bytes each. Type 0 answers A 1 when the value was there, else 0. Type 1 goes to the routine with
; the comparison's SC on the stack above the call's own frame, so it takes that off and returns with RETE (our
; reading of "use byte POP to receive the flag").
probe:
	ld a, [ix+0]
	cp a, #0x01
	jrs z, .routine
	push hl
	push ep
	cars .look
	ld a, #1
	jrs z, .same
	ld a, #0
.same:
	pop ep
	pop hl
	rete
.routine:
	cars .look
	push sc
	ld l, [ix+8]
	ld a, [ix+10]
	sll a						; the bank: bits 15-22
	ld b, a
	ld a, [ix+9]
	bit a, #0x80
	jrs z, .even
	inc b
.even:
	and a, #0x7f
	ld h, a
	ld a, b
	cp a, #0
	jrs z, .bank0				; bank 0 is always there, at 0000-7FFF
	ld a, h
	or a, #0x80
	ld h, a
	ld a, b
.bank0:
	ld nb, a
	jp hl
.look:
	ld a, [ix+3]
	ld ep, a
	ld l, [ix+1]
	ld h, [ix+2]
	ld [hl], #0xff
	ld a, [ix+6]
	ld ep, a
	ld l, [ix+4]
	ld h, [ix+5]
	ld a, [ix+7]
	cp a, [hl]
	ret

infraredPulse:					; 4c: 2 written at IY, 0 after 16 clocks for each of B, which is at 0 then
	ld [iy], #0x02
.wait:
	djr nz, .wait				; (4 bus cycles of 4 clocks)
	ld [iy], #0x00
	rete

; ---- Sleeping. The CPU halts until an interrupt it would take.

sleepDark:						; 22: the display off until any interrupt the program has on
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld [br:LCD_CTRL], #0xae
	ld sc, #0
	halt
	ld [br:LCD_CTRL], #0xaf
	pop ep
	pop br
	rete

sleepLit:						; 23: the display left on
	ld sc, #0
	halt
	rete

; Until the power key is pressed, with every other interrupt off. SC and HALT run together (a write to SC holds
; interrupts off for one instruction), so a press between the look and the halt isn't missed.
untilPower:
	ld a, #0
	ld [br:IRQ_PRI1], a
	ld [br:IRQ_PRI3], a
	ld [br:IRQ_ENA1], a
	ld [br:IRQ_ENA2], a
	ld [br:IRQ_ENA4], a
	ld [br:IRQ_ACT3], #0xff
	or [br:SYS_CTRL3], #0x20	; suspended: powerKey takes this bit off
	ld [br:IRQ_PRI2], #0x0c
	ld [br:IRQ_ENA3], #0x80
.look:
	ld sc, #0xc0
	bit [br:SYS_CTRL3], #0x20
	jrs z, .pressed
	ld sc, #0x80
	halt
	jrs .look
.pressed:
	ret

powerKey:						; the interrupt: the BIOS's own while suspended, else the program's
	push br
	push ep
	ld ep, #0
	ld br, #REG
	bit [br:SYS_CTRL3], #0x20
	jrs nz, .waking
	pop ep
	pop br
	jrl GAME + 6*15
.waking:
	and [br:SYS_CTRL3], #0xdf
	ld [br:IRQ_ACT3], #0x80
	pop ep
	pop br
	rete

suspend:						; 21: off until the power key, then on from here
	push ba
	push hl
	push br
	push ep
	ld ep, #0
	ld br, #REG
	ld hl, [0x2020]				; the interrupts and the PRC as they are, on the stack
	push hl
	ld hl, [0x2022]
	push hl
	ld hl, [0x2024]
	push hl
	ld a, [br:IRQ_ENA4]
	push a
	ld a, [br:PRC_MODE]
	push a
	ld a, [br:AUD_VOL]
	push a
	ld [br:PRC_MODE], #0
	ld [br:AUD_VOL], #0
	and [br:IO_DATA], #0xef		; the motor still
	ld [br:LCD_CTRL], #0xae
	carl untilPower
	ld [br:LCD_CTRL], #0xaf
	pop a
	ld [br:AUD_VOL], a
	pop a
	ld [br:PRC_MODE], a
	pop a
	ld [br:IRQ_ENA4], a
	pop hl
	ld [0x2024], hl
	pop hl
	ld [0x2022], hl
	pop hl
	ld [0x2020], hl
	pop ep
	pop br
	pop hl
	pop ba
	rete

ejected:						; 13
shutdown:						; 24: off until the power key, then the game from its start. The second counter
	ld sc, #0xc0				; runs on, as "the clock is set" tells the game
	ld sp, #0x2000
	ld br, #REG
	ld ep, #0
	carl quiet
off:
	ld [br:LCD_CTRL], #0xae
	carl untilPower
	jrl warmStart

	.include "intro/pokemini.s"
	.include "pokemini-intro.s"

	.org INTRO_SKIP
	.db 0, 0xff
