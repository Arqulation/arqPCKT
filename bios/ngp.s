; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; arqPCKT's open BIOS for the Neo Geo Pocket and the Neo Geo Pocket Color, one image for both. bios/README.md says
; where what each call does comes from, and what is only our reading.
; A system call has its number in W of register bank 3, and its arguments in the rest of that bank. It leaves its
; answer in A of bank 3 and every other register as it was, but for those a call is there to change.

; ---- The CPU's own registers (TMP95C061)
.equ TRUN	0x20
.equ P9CR_SET	0x18		; (named for where they sit; the console sets 18, 1A and 1B for the link)
.equ P9FC_SET	0x1a
.equ TREG0	0x22
.equ TREG1	0x23
.equ T01MOD	0x24
.equ TFFCR	0x25
.equ TREG2	0x26
.equ TREG3	0x27
.equ T23MOD	0x28
.equ T4MOD	0x38
.equ T5MOD	0x48
.equ MSAR0	0x3c
.equ MAMR0	0x3d
.equ MSAR1	0x3e
.equ MAMR1	0x3f
.equ SC0BUF	0x50
.equ SC0CR	0x51
.equ SC0MOD	0x52
.equ BR0CR	0x53
.equ B0CS	0x68
.equ B1CS	0x69
.equ BEXCS	0x6c
.equ WDMOD	0x6e
.equ WDCR	0x6f
.equ INTE0AD	0x70		; the clock's alarm
.equ INTE45	0x71		; vertical blank (low), the Z80 (high)
.equ INTES0	0x77		; the serial port: a byte in (low), one out (high)
.equ IIMC	0x7b
.equ DMA0V	0x7c
; ---- The console's
.equ GEAR	0x80		; the CPU's clock: 6.144 MHz halved this many times
.equ RTC_ON	0x90
.equ RTC	0x91		; year, month, day, hour, minute, second, all BCD, and the day of the week
.equ PSG_RIGHT	0xa0
.equ PSG_LEFT	0xa1
.equ DAC	0xa2
.equ PAD	0xb0
.equ POWER	0xb1		; bit 0: 0 while the power button is held
.equ RTS	0xb2		; bit 0: 1 has the other console wait
.equ NMI	0xb3		; bit 2: the power button's interrupt on
.equ PSG_ON	0xb8		; 55 on, aa off
.equ Z80_ON	0xb9
.equ Z80_PORT	0xbc		; the byte the CPU and the Z80 pass each other
; ---- The display (K1GE, and K2GE in the Color)
.equ LCD_IRQ	0x8000
.equ WINDOW	0x8002		; left, top, width, height
; (the line the display is on, 152 and up in the vertical blank)
.equ LCD_AT	0x8009
.equ LCD_STATUS	0x8010		; bit 6: in the vertical blank
.equ LCD_CTRL	0x8012
.equ SPRITE_X	0x8020
.equ PLANE_ORDER	0x8030
.equ SCROLL	0x8032
.equ SHADES	0x8100		; the three layers' two palettes of three shades each
.equ BACK	0x8118
.equ COLOURS	0x8200		; the Color's palettes
.equ COMPAT	0x8380		; those a black-and-white game is shown in, then the background's and the window's
.equ LCD_MODE	0x87e2		; bit 7: as a Neo Geo Pocket
.equ LCD_LOCK	0x87f0		; aa lets LCD_MODE be written, 55 no more
.equ SPRITES	0x8800
.equ SPRITE_PALS	0x8c00
.equ PLANE1	0x9000
.equ TILES	0xa000

; ---- What the BIOS keeps in the RAM's last KiB, at the places games look for it
.equ STACK	0x6c00		; the program's stack, down from here
.equ CART_START	0x6c00
.equ CART_ID	0x6c04
.equ CART_NAME	0x6c08
.equ LEVELS	0x6c24		; the bytes last written to INTE0AD on: 70, 71, -, 73, 74, -, 79, 7a
.equ CART_THERE	0x6c55
.equ CARD	0x6c58		; the flash chips at 200000 and 800000: 0 none, 1 4 Mbit, 2 8 Mbit, 3 16 Mbit
.equ TX_RING	0x6c80
.equ RX_RING	0x6cc0
.equ TX_COUNT	0x6d00
.equ RX_COUNT	0x6d01
.equ TX_FIRST	0x6d02
.equ RX_FIRST	0x6d03
.equ TX_BUSY	0x6d04
.equ RING_OVER	0x6d05		; bit 0: more to send than fits, bit 1: more came than fits
.equ RX_ERRORS	0x6d06		; as RECVSTATUS gives them
.equ BATTERY	0x6f80
.equ LEVER	0x6f82
.equ ALARM_USER	0x6f83		; bit 6: the program's own alarm wanted
.equ BOOT	0x6f84		; 40 switched on, 20 resumed
.equ SHUTDOWN	0x6f85		; bit 7: the power button pressed
.equ ANSWER	0x6f86		; bit 7: the program wants to resume
.equ LANGUAGE	0x6f87
.equ MODEL	0x6f91		; 10 a Color, 0 a Neo Geo Pocket
.equ GAME_MODE	0x6f95
.equ VECTORS	0x6fb8		; the program's interrupts
.equ V_ALARM	0x6fc8
.equ V_BLANK	0x6fcc
.equ V_RX	0x6fe4		; (the documents call it the sending one; its number is the receiving one's)
.equ V_TX	0x6fe8
; Its own (6c7a stays 0: arqPCKT, as ares, takes another value for the original's sign that it has started)
.equ MARK	0x6c60		; "open" once the settings are made
.equ KEPT_LANGUAGE	0x6c64
.equ GEAR_AUTO	0x6c65
.equ OFF_COUNT	0x6c66
.equ RESUME	0x6c67		; a5: the program that switched off wants to go on
.equ RESUME_ID	0x6c68
.equ ALARM_ON	0x6c70		; then its day, hour and minute, ff for any
.equ ALARM_DAY	0x6c71
.equ ALARM_HOUR	0x6c72
.equ ALARM_MINUTE	0x6c73
.equ FIELDS	0x6c30		; the settings screen's: language, year, month, day, hour, minute, and which is chosen
.equ CHOSEN	0x6c36
.equ HELD	0x6c37

.equ OPTION	0x40
.equ WATCHDOG_FED	0x4e

	.org 0xff0000


; ==== Switched off, and on

; The batteries put in: off, until the power button
reset:
	ld.b (GEAR),0

; Switched off: everything stopped, until the power button
off:
	di
	ldf 0
	ld xsp,STACK
	calr quiet
	ld.b (SHUTDOWN),0
	ld.b (NMI),0x04
.wait:
	halt
	bit 7,(SHUTDOWN)
	jr z,.wait

start:
	ld.b (GEAR),0
	calr quiet
	; The cartridge's two chips, on an 8-bit bus with no waits
	ld.b (MSAR0),0x20
	ld.b (MAMR0),0xff
	ld.b (B0CS),0x17
	ld.b (MSAR1),0x80
	ld.b (MAMR1),0x7f
	ld.b (B1CS),0x17
	ld.b (BEXCS),0x03
	; The settings, from the RAM the battery keeps, or as new
	ld xwa,0x6e65706f
	cp xwa,(MARK)
	jr z,.kept
	ld xhl,STACK
	ld bc,0x200
	calr clear
	ld.b (KEPT_LANGUAGE),1
	ld xhl,firstDay
	ld xde,RTC
	ld bc,7
	ldir
	ld.b (RTC_ON),1
	ld xwa,0x6e65706f
	ld (MARK),xwa
.kept:
	; Everything else in the RAM's last KiB from nothing
	ld xhl,STACK
	ld bc,(MARK - STACK) / 2
	calr clear
	ld.b (GEAR_AUTO),0
	ld.b (OFF_COUNT),0
	ld.w (ALARM_ON),0
	ld xhl,TX_RING
	ld bc,(0x7000 - TX_RING) / 2
	calr clear
	ld.w (BATTERY),0x3ff
	ld.b (ALARM_USER),0x40
	ld.b (BOOT),0x40
	ld a,(KEPT_LANGUAGE)
	ld (LANGUAGE),a
	ld a,(PAD)
	and a,0x7f
	ld (LEVER),a
	; A Color keeps what's written to its mode register
	ld.b (LCD_LOCK),0xaa
	ld.b (LCD_MODE),0x80
	bit 7,(LCD_MODE)
	jr z,.mono
	ld.b (MODEL),0x10
.mono:
	ld xhl,VECTORS
	ld xwa,nothing
	ld b,18
.vector:
	ld (xhl+),xwa
	djnz b,.vector
	calr display
	calr intro					; (the opening: it leaves the display as display does)
	; The flash chips
	ld xix,0x200000
	calr chipType
	ld (CARD),a
	ld xix,0x800000
	calr chipType
	ld (CARD + 1),a
	; Option held: the settings first. No program: the settings are all there is
	bit 6,(LEVER)
	jr nz,.settings
.program:
	ld xhl,(0x20001c)
	ld xwa,xhl
	srl 16,xwa
	cp wa,0x20
	jr ult,.settings
	cp wa,0x40
	jr ult,.there
	cp wa,0x80
	jr ult,.settings
	cp wa,0xa0
	jr ult,.there
.settings:
	calr introEnd
	calr settings
	jr .program
.there:
	push xhl
	calr introEnd
	pop xhl
	; What the cartridge says of itself
	ld (CART_START),xhl
	ld xwa,(0x200020)
	ld (CART_ID),xwa
	ld (0x6e82),xwa
	ld xhl,0x200024
	ld xde,CART_NAME
	ld bc,12
	ldir
	ld.b (CART_THERE),1
	ld a,(0x200023)
	cp a,0x10
	jr nz,.asPocket				; a black-and-white game: LCD_MODE stays as it is
	bit 4,(MODEL)
	jr z,.asPocket
	ld.b (LCD_MODE),0
	ld.b (GAME_MODE),0x10
.asPocket:
	ld.b (LCD_LOCK),0x55
	; A program that asked to be resumed finds 4000-5fff as it left it; any other finds the RAM clear
	cp.b (RESUME),0xa5
	jr nz,.fresh
	ld wa,(RESUME_ID)
	cp wa,(CART_ID)
	jr nz,.fresh
	ld.b (BOOT),0x20
	ld xhl,0x6000
	ld bc,(STACK - 0x6000) / 2
	jr .clear
.fresh:
	ld xhl,0x4000
	ld bc,(STACK - 0x4000) / 2
.clear:							; (the stack too, so with no call)
	ld xde,xhl
	add xde,2
	ld.w (xhl),0
	dec 1,bc
	ldir.w
	ld.b (RESUME),0
	; The console's sign that it has started (a program reads it)
	ld xwa,0x5aa5a5a5
	ld (0x6c7a),xwa
	; The byte to the Z80 left at FE, the console's sign that its sound is ready: programs that load a sound
	; program of their own read it before they tell it anything, and go no further without it
	ld.b (Z80_PORT),0xfe
	; A program always starts at the same line of the display, 161 as on the console, whether or not the opening
	; played: some time their start by the vertical blank, or count while they wait for it, and draw their random
	; numbers from that. The prescaler starts again there too, for the timers
.line:
	cp.b (LCD_AT),161
	jr nz,.line
	ld.b (TRUN),0
	; The interrupts as a program finds them: the vertical blank's at level 4 and the Z80's at 5 (none comes
	; until it says ei), the power button's on, and the watchdog's
	ld.b (INTE45),0xdc
	ld.b (LEVELS + 1),0xdc
	ld.b (NMI),0x04
	ld.b (TRUN),0x80
	; The timers set up as a program finds them, stopped: each clocked by the prescaler (timer 2 by its
	; second tap, not by timer 1), so a program that changes only the bits it needs and starts one gets its
	; interrupt. Seen on the console by tracing what programs find
	ld.b (T01MOD),0x03
	ld.b (T23MOD),0x05
	ld.b (TFFCR),0xfc
	ld.b (TREG0),0x01
	ld.b (TREG1),0x90
	ld.b (TREG2),0x90
	ld.b (TREG3),0x62
	; Timer 4's mode also picks the INT4 pin's edge: the falling one, where the display's vertical blank begins
	; (line 152). Left at 0 it's the rising one, where the blank ends, and a program's vertical blank interrupt
	; comes when the blank is over
	ld.b (T4MOD),0x30
	ld.b (T5MOD),0x30
	; The serial port as programs find it
	ld.b (SC0MOD),0x69
	ld.b (SC0CR),0x20
	ld.b (BR0CR),0x15
	ld.b (WDMOD),0xf0
	ld.b (WDCR),WATCHDOG_FED
	ldf 3						; (bank 3's XHL as the console leaves it)
	ld xhl,0x5040
	ldf 0
	ld wa,0
	ldc intnest,wa
	ld xsp,STACK
	ld xhl,(CART_START)
	push xhl
	ld xwa,0
	ld xbc,0
	ld xde,0
	ld xhl,0
	; XIX and XIY left pointing into the BIOS, where a write does nothing, and XIZ at 6480, as a program finds them
	; on the console: one clears 400 words through XIX without setting it first, and with 0 there it cleared every
	; I/O register and ran off into its own data
	lda xix,start
	lda xiy,firstDay
	ld xiz,0x6480
	ret

firstDay:						; 1 January 2000, a Saturday, 12:00
	.db 0x00, 0x01, 0x01, 0x12, 0x00, 0x00, 0x06

; BC words from XHL on cleared
clear:
	ld xde,xhl
	add xde,2
	ld.w (xhl),0
	dec 1,bc
	ldir.w
	ret

; Everything that runs stopped, and the display blank
quiet:
	ld.b (WDMOD),0x70			; the watchdog off
	ld.b (WDCR),0xb1
	ld.b (NMI),0
	ld xhl,INTE0AD
	ld b,16						; every interrupt off, and no micro DMA
.off:
	ld.b (xhl+),0
	djnz b,.off
	ld.b (TRUN),0x80
	ld.b (SC0MOD),0
	ld.b (RTS),1
	ld.b (Z80_ON),0xaa
	ld.b (PSG_ON),0x55			; its four voices silent, and it off
	ld a,0x9f
.voice:
	ld (PSG_RIGHT),a
	ld (PSG_LEFT),a
	add a,0x20
	jr nc,.voice
	ld.b (PSG_ON),0xaa
	ld.w (DAC),0x8080
	ld xwa,0
	ld (WINDOW),xwa
	ret

; The display cleared, its settings those of a reset, greys for a black-and-white game in a Color, and the font
display:
	ld.b (LCD_IRQ),0xc0
	ld.b (LCD_CTRL),0
	ld.w (SPRITE_X),0
	ld.b (PLANE_ORDER),0
	ld xwa,0
	ld (SCROLL),xwa
	ld.b (BACK),0x80
	ld xhl,SHADES
	ld b,6
.shades:						; shades 2, 4 and 7 for each layer's colours 1, 2 and 3
	ld.w (xhl+),0x0200
	ld.w (xhl+),0x0704
	djnz b,.shades
	ld xhl,SPRITES
	ld bc,0x80
	calr clear
	ld xhl,SPRITE_PALS
	ld bc,0x20
	calr clear
	ld xhl,PLANE1
	ld bc,(TILES + 0x2000 - PLANE1) / 2
	calr clear
	bit 4,(MODEL)
	jr z,.font
	ld xhl,COLOURS
	ld b,32
	calr greys
.font:
	ld a,3
	jrl loadFont

; B palettes of eight greys at XHL, white first
greys:
	ld wa,0xfff
.grey:
	ld (xhl+),wa
	sub wa,0x222
	jr nc,.grey
	djnz b,greys
	ret

; ==== The interrupts

; To the program's own, by a return to it, so every register and flag is as it was
.equ FIRST	VECTORS
swi3:
	push.w (FIRST + 0x02)
	push.w (FIRST)
	ret
swi4:
	push.w (FIRST + 0x06)
	push.w (FIRST + 0x04)
	ret
swi5:
	push.w (FIRST + 0x0a)
	push.w (FIRST + 0x08)
	ret
swi6:
	push.w (FIRST + 0x0e)
	push.w (FIRST + 0x0c)
	ret
alarm:
	push.w (FIRST + 0x12)
	push.w (FIRST + 0x10)
	ret
z80:
	push.w (FIRST + 0x1a)
	push.w (FIRST + 0x18)
	ret
timer0:
	push.w (FIRST + 0x1e)
	push.w (FIRST + 0x1c)
	ret
timer1:
	push.w (FIRST + 0x22)
	push.w (FIRST + 0x20)
	ret
timer2:
	push.w (FIRST + 0x26)
	push.w (FIRST + 0x24)
	ret
timer3:
	push.w (FIRST + 0x2a)
	push.w (FIRST + 0x28)
	ret
byteIn:
	push.w (V_RX + 2)
	push.w (V_RX)
	ret
byteOut:
	push.w (V_TX + 2)
	push.w (V_TX)
	ret
dma0:
	push.w (FIRST + 0x3a)
	push.w (FIRST + 0x38)
	ret
dma1:
	push.w (FIRST + 0x3e)
	push.w (FIRST + 0x3c)
	ret
dma2:
	push.w (FIRST + 0x42)
	push.w (FIRST + 0x40)
	ret
dma3:
	push.w (FIRST + 0x46)
	push.w (FIRST + 0x44)
	ret

nothing:
	reti

powerKey:
	set 7,(SHUTDOWN)
	reti

; The vertical blank: the buttons for the program, and what waits on time; then the program's own
blank:
	ld.b (WDCR),WATCHDOG_FED		; the watchdog fed every frame, as on the console (a program that leaves it to the BIOS
						; was switched off by it every two seconds)
	push xwa
	ld a,(PAD)
	and a,0x7f
	ld (LEVER),a
	jr z,.gear
	cp.b (GEAR_AUTO),0			; a button at a lower clock, where the program asked for it: full speed
	jr z,.gear
	ld.b (GEAR),0
	ld.b (GEAR_AUTO),0
.gear:
	bit 7,(SHUTDOWN)			; a program that hasn't switched off 4 seconds after it was asked: off
	jr z,.on
	inc.b 1,(OFF_COUNT)
	cp.b (OFF_COUNT),240
	jrl uge,off
.on:
	cp.b (ALARM_ON),0
	jr z,.done
	ld a,(RTC + 4)
	calr due
	jr nz,.done
	ld.b (ALARM_ON),0
	bit 6,(ALARM_USER)
	jr z,.done
	lda xwa,.done				; the program's alarm, as an interrupt that comes back here
	push xwa
	push sr
	push.w (V_ALARM + 2)
	push.w (V_ALARM)
	ret
.done:
	pop xwa
	push.w (V_BLANK + 2)
	push.w (V_BLANK)
	ret

; Z when the alarm's minute (the clock's in A), hour and day are now
due:
	cp a,(ALARM_MINUTE)
	jr z,.hour
	cp.b (ALARM_MINUTE),0xff
	ret nz
.hour:
	ld a,(RTC + 3)
	cp a,(ALARM_HOUR)
	jr z,.day
	cp.b (ALARM_HOUR),0xff
	ret nz
.day:
	ld a,(RTC + 2)
	cp a,(ALARM_DAY)
	ret z
	cp.b (ALARM_DAY),0xff
	ret

; ==== The system calls

; swi 1: the call, with interrupts held
call:
	di
	ldf 3
	push xix
	push wa
	ld a,w
	cp a,(callsEnd - calls) / 4
	jr uge,.none
	extz wa
	sla 2,wa
	ld xix,calls
	ld xix,(xix+wa)
	pop wa
	call (xix)
	pop xix
	reti
.none:
	pop wa
	pop xix
	reti

none:
	ret

; 0: switched off
shutdown:
	bit 7,(ANSWER)
	jrl z,off
	ld.b (RESUME),0xa5
	ld wa,(CART_ID)
	ld (RESUME_ID),wa
	jrl off

; 1: the CPU's clock halved B times; C: back to full speed at the first button pressed
clockGear:
	push bc
	cp b,4
	jr ule,.fits
	ld b,4
.fits:
	ld (GEAR_AUTO),c
	ld (GEAR),b
	pop bc
	ret

; 2: the clock's seven bytes to XHL, all from one second
rtcGet:
	push xde
	push xhl
	push bc
	push a
	ld xde,xhl
.again:
	ld xhl,RTC
	ld b,7
.byte:
	ld a,(xhl+)
	ld (xde+),a
	djnz b,.byte
	sub xde,7
	ld a,(RTC + 5)
	cp a,(xde+5)
	jr nz,.again
	pop a
	pop bc
	pop xhl
	pop xde
	ld a,0
	ret

; 4: interrupt C's level to B (5 at most): the alarm, the Z80, timers 0-3, the ends of micro DMA 0-3
levelSet:
	cp c,9
	ret ugt
	push xhl
	push bc
	push de
	ld e,b
	and e,0x7f
	cp e,5
	jr ule,.fits
	ld e,5
.fits:
	or e,0x08
	ld d,0xf0					; the other half of the byte, kept
	bit 0,c
	jr z,.low
	sla 4,e
	ld d,0x0f
.low:
	ld xhl,levelPlaces
	extz bc
	ld c,(xhl+bc)
	ld xhl,LEVELS - 0x70
	cp c,0x79
	jr ult,.copy
	sub xhl,3
.copy:
	and d,(xhl+bc)
	or d,e
	ld (xhl+bc),d
	ld xhl,0
	ld (xhl+bc),d
	pop de
	pop bc
	pop xhl
	ld a,0
	ret
levelPlaces:
	.db 0x70, 0x71, 0x73, 0x73, 0x74, 0x74, 0x79, 0x79, 0x7a, 0x7a

; 5: the font to the first 256 characters: A's low half the letters' colour, its high half that around them
fontSet:
	calr loadFont
	ld a,0
	ret

loadFont:
	push xhl
	push xde
	push xbc
	push xwa
	push xix
	push xiy
	ld d,a
	and a,3
	calr four
	ld e,a						; E the letters' colour in each dot of a byte, D the other
	ld a,d
	srl 4,a
	and a,3
	calr four
	ld d,a
	ld xix,font
	ld xiy,TILES
	ld xhl,nibbles
	ld bc,2048
.row:
	ld a,(xix)
	and a,0x0f
	calr dots					; the right half first
	ld a,(xix+)
	srl 4,a
	calr dots
	djnz bc,.row
	pop xiy
	pop xix
	pop xwa
	pop xbc
	pop xde
	pop xhl
	ret

dots:							; A's four dots to (XIY+)
	ld a,(xhl+a)
	ld w,a
	and a,e
	cpl w
	and w,d
	or a,w
	ld (xiy+),a
	ret

four:							; colour A in each of a byte's four dots
	ld w,a
	sla 2,a
	or a,w
	ld w,a
	sla 4,a
	or a,w
	ret

nibbles:
	.db 0x00, 0x03, 0x0c, 0x0f, 0x30, 0x33, 0x3c, 0x3f, 0xc0, 0xc3, 0xcc, 0xcf, 0xf0, 0xf3, 0xfc, 0xff

; ---- The cartridge's flash (AMD's commands): the program can't run or be interrupted while it is written, so these
; run with interrupts held

; In: A the chip. Out: XIX where it is, and its type in W; or C set where there is none
chip:
	ld xix,0x200000
	ld w,(CARD)
	cp a,0
	jr z,.which
	ld xix,0x800000
	ld w,(CARD + 1)
	cp a,1
	jr nz,.none
.which:
	cp w,0
	jr z,.none
	rcf
	ret
.none:
	scf
	ret

; A command's start: aa, 55 and then A
command:
	ld.b (xix+0x5555),0xaa
	ld.b (xix+0x2aaa),0x55
	ld (xix+0x5555),a
	ret

; The type of the chip at XIX, from the size it names itself with, to A
chipType:
	ld a,0x90
	calr command
	ld w,(xix+1)
	ld.b (xix),0xf0
	ld a,1
	cp w,0xab
	ret z
	ld a,2
	cp w,0x2c
	ret z
	ld a,3
	cp w,0x2f
	ret z
	ld a,0
	ret

; The watchdog stopped, and the cartridge writable (WDMOD 14, as programs that write it themselves have it)
flashOpen:
	ld.b (WDMOD),0x14
	ld.b (WDCR),0xb1
	ret
flashClose:
	ld.b (xix),0xf0
	ld.b (WDMOD),0xf0
	ld.b (WDCR),WATCHDOG_FED
	ret

; Until (XHL) reads A. C set if it never does
flashWait:
	push xbc
	ld xbc,0x100000				; (a block's erase takes a second at most)
.look:
	cp a,(xhl)
	jr z,.done
	sub xbc,1
	jr nz,.look
	pop xbc
	scf
	ret
.done:
	pop xbc
	rcf
	ret

; 6: BC pages of 256 bytes from XHL to the chip A's byte XDE on
flashWrite:
	push sr
	di
	push xix
	push xiy
	push xhl
	push xde
	push xbc
	calr chip
	jr c,.failed
	calr flashOpen
	ld xiy,xhl
	ld xhl,xix
	add xhl,xde
	cp bc,0
	jr z,.written
.page:
	ld e,0
.byte:
	ld a,0xa0
	calr command
	ld a,(xiy+)
	ld (xhl),a
	calr flashWait
	jr c,.stopped
	inc 1,xhl
	djnz e,.byte
	djnz bc,.page
.written:
	calr flashClose
	ld a,0
	jr .out
.stopped:
	calr flashClose
.failed:
	ld a,0xff
.out:
	pop xbc
	pop xde
	pop xhl
	pop xiy
	pop xix
	pop sr
	ret

; 7: the whole chip A erased
flashEraseAll:
	push sr
	di
	push xix
	push xhl
	calr chip
	jr c,.failed
	calr flashOpen
	ld a,0x80
	calr command
	ld a,0x10
	calr command
	; its last byte is the last to go
	ld xhl,0x40000
.size:
	add xhl,xhl
	djnz w,.size
	sub xhl,1
	add xhl,xix
	calr erased
	jr .out
.failed:
	ld a,0xff
.out:
	pop xhl
	pop xix
	pop sr
	ret

; An erase waited for at (XHL), and its answer in A
erased:
	ld a,0xff
	calr flashWait
	ld a,0xff
	jr c,.failed
	ld a,0
.failed:
	jrl flashClose

; Block B of a chip of type W, at XIX, to XHL: 64 KiB each, but the last 64 KiB in 32, 8, 8 and 16. C set past them
block:
	push wa
	push bc
	ld a,2						; how many 64 KiB: 8, 16 or 32
.size:
	add a,a
	djnz w,.size
	add a,a
	dec 1,a
	cp b,a						; A the last 64 KiB's number
	jr ult,.whole
	sub b,a
	cp b,4
	jr uge,.none
	ld c,b
	extz bc
	ld xhl,parts
	ld c,(xhl+bc)
	jr .at
.whole:
	ld a,b
	ld c,0
.at:							; A x 64 KiB and C x 256 bytes
	ld b,0
	sla 8,bc
	ld xhl,0
	ld l,a
	sla 16,xhl
	ld hl,bc
	add xhl,xix
	pop bc
	pop wa
	rcf
	ret
.none:
	pop bc
	pop wa
	scf
	ret
parts:
	.db 0x00, 0x80, 0xa0, 0xc0

; 8: the chip A's block B erased
flashErase:
	push sr
	di
	push xix
	push xhl
	calr chip
	jr c,.failed
	calr block
	jr c,.failed
	calr flashOpen
	ld a,0x80
	calr command
	ld.b (xix+0x5555),0xaa
	ld.b (xix+0x2aaa),0x55
	ld.b (xhl),0x30
	calr erased
	jr .out
.failed:
	ld a,0xff
.out:
	pop xhl
	pop xix
	pop sr
	ret

; 0d: the chip A's blocks from B on, D of them, never to be written again
flashProtect:
	push sr
	di
	push xix
	push xhl
	push bc
	push de
	calr chip
	jr c,.failed
	calr flashOpen
	cp d,0
	jr z,.done
.block:
	calr block
	jr c,.stopped
	ld a,0x9a
	calr command
	ld.b (xix+0x5555),0xaa
	ld.b (xix+0x2aaa),0x55
	ld.b (xhl),0x9a
	inc 1,b
	djnz d,.block
.done:
	calr flashClose
	ld a,0
	jr .out
.stopped:
	calr flashClose
.failed:
	ld a,0xff
.out:
	pop de
	pop bc
	pop xhl
	pop xix
	pop sr
	ret

; 9: the program's alarm: on day QC, at hour B and minute C, ff for any
alarmSet:
	push sr
	di
	ld a,qc
	ld (ALARM_DAY),a
	ld (ALARM_HOUR),b
	ld (ALARM_MINUTE),c
	ld.b (ALARM_ON),1
	pop sr
	ld a,0
	ret

; 0b: an alarm that would switch the console on. Taken, and never heard: arqPCKT has no console left off
alarmDownSet:
	ld a,0
	ret

; 0e: the Color's display as itself (A 10) or as a Neo Geo Pocket's (0)
modeSet:						; A kept, and the mode kept at 6F95 too, as programs find it
	bit 4,(MODEL)
	ret z
	push wa
	ld.b (LCD_LOCK),0xaa
	cp a,0x10
	ld a,0
	jr uge,.color
	ld a,0x80
.color:
	ld (LCD_MODE),a
	pop wa
	ld (GAME_MODE),a
	ld.b (LCD_LOCK),0x55
	cp a,0x10
	ret

; ---- The link cable: 19200 baud, each way through a ring of 64 bytes

; 10
comInit:
	push sr
	di
	push xhl
	ld.b (P9FC_SET + 1),1		; the serial port's pins given to it, as the console does
	ld.b (P9FC_SET),1
	ld.b (P9CR_SET),0x3f
	ld.b (SC0MOD),0x49			; 8 bits, at the rate BR0CR gives, sent while the other console lets it
	ld.b (SC0CR),0
	ld.b (BR0CR),0x05
	or.b (TRUN),0x80			; the prescaler on, the timers left as they are (as on the console)
	ld.b (RTS),1
	ld xhl,0
	ld (TX_COUNT),xhl
	ld (TX_BUSY),xhl
	ld xhl,comIn
	ld (V_RX),xhl
	ld xhl,comOut
	ld (V_TX),xhl
	ld.b (INTES0),0xee			; both at 6, above the vertical blank's (the console's level)
	pop xhl
	pop sr
	ld a,0
	ret

; 11: what waits to be sent, sent
comSendStart:
	push sr
	di
	cp.b (TX_BUSY),0
	jr nz,.sending
	calr sendNext
.sending:
	pop sr
	ld a,0
	ret

; The next byte out, if there is one
sendNext:
	push xhl
	push wa
	cp.b (TX_COUNT),0
	jr nz,.more
	ld.b (TX_BUSY),0
	jr .done
.more:
	ld.b (TX_BUSY),1
	dec.b 1,(TX_COUNT)
	ld a,(TX_FIRST)
	ld xhl,TX_RING
	ld w,(xhl+a)
	inc 1,a
	and a,63
	ld (TX_FIRST),a
	ld (SC0BUF),w
.done:
	pop wa
	pop xhl
	ret

; 12
comReceiveStart:
	or.b (SC0MOD),0x20
	and.b (RTS),0xfe
	ld a,0
	ret

; 13: B to be sent. A ff when there's no room
comCreate:
	push sr
	di
	push xhl
	push wa
	ld a,(TX_COUNT)
	cp a,64
	jr uge,.full
	add a,(TX_FIRST)
	and a,63
	ld xhl,TX_RING
	ld (xhl+a),b
	inc.b 1,(TX_COUNT)
	pop wa
	pop xhl
	pop sr
	ld a,0
	ret
.full:
	set 0,(RING_OVER)
	pop wa
	pop xhl
	pop sr
	ld a,0xff
	ret

; 14: a byte that came, to B. A 1 when there's none
comGet:
	push sr
	di
	push xhl
	push wa
	cp.b (RX_COUNT),0
	jr z,.empty
	dec.b 1,(RX_COUNT)
	ld a,(RX_FIRST)
	ld xhl,RX_RING
	ld b,(xhl+a)
	inc 1,a
	and a,63
	ld (RX_FIRST),a
	pop wa
	pop xhl
	pop sr
	ld a,0
	ret
.empty:
	pop wa
	pop xhl
	pop sr
	ld a,1
	ret

; 15, 16: the other console let send, or not
comOnRts:
	and.b (RTS),0xfe
	ld a,0
	ret
comOffRts:
	or.b (RTS),0x01
	ld a,0
	ret

; 17, 18: how many bytes wait, in A, and in W bit 0 the ring overrun, bits 1-3 the framing, parity and overrun errors
comSendStatus:
	push sr
	di
	ld wa,0
	ld a,(RING_OVER)
	and a,1
	ld w,a
	res 0,(RING_OVER)
	ld a,(TX_COUNT)
	pop sr
	ret
comReceiveStatus:
	push sr
	di
	ld a,(RING_OVER)
	srl 1,a
	and a,1
	or a,(RX_ERRORS)
	ld w,a
	res 1,(RING_OVER)
	ld.b (RX_ERRORS),0
	ld a,(RX_COUNT)
	pop sr
	ret

; 19: B bytes from XHL to be sent: B those left, XHL moved on. A ff when they didn't all fit
comCreateBuffer:
	cp b,0
	jr z,.done
	push c
	ld c,b
.byte:
	ld b,(xhl)
	calr comCreate
	cp a,0
	jr nz,.full
	inc 1,xhl
	djnz c,.byte
.full:
	ld b,c
	pop c
	ret
.done:
	ld a,0
	ret

; 1a: B bytes that came, to XHL: B those still wanted, XHL moved on. A 1 when there weren't as many
comGetBuffer:
	cp b,0
	jr z,.done
	push c
	ld c,b
.byte:
	calr comGet
	cp a,0
	jr nz,.empty
	ld (xhl+),b
	djnz c,.byte
.empty:
	ld b,c
	pop c
	ret
.done:
	ld a,0
	ret

; A byte in
comIn:
	push xhl
	push wa
	ld a,(SC0CR)				; the errors go as they're read: framing, parity and overrun in bits 2-4
	srl 1,a
	and a,0x0e
	or (RX_ERRORS),a
	ld w,(SC0BUF)
	ld a,(RX_COUNT)
	cp a,64
	jr uge,.full
	add a,(RX_FIRST)
	and a,63
	ld xhl,RX_RING
	ld (xhl+a),w
	inc.b 1,(RX_COUNT)
	jr .done
.full:
	set 1,(RING_OVER)
.done:
	pop wa
	pop xhl
	reti

; A byte gone
comOut:
	calr sendNext
	reti

; ==== The settings screen: the language, and the clock, which starts as Option's let go

settings:
	; What is there now
	ld a,(KEPT_LANGUAGE)
	ld (FIELDS),a
	ld xhl,RTC
	ld xde,FIELDS + 1
	ld bc,5
	ldir
	ld.b (CHOSEN),0
	ld.b (HELD),0xff
	ld.b (WINDOW + 2),160
	ld.b (WINDOW + 3),152
	ld.b (WINDOW),0
	ld.b (WINDOW + 1),0
	ld xhl,texts
.text:							; where, then the text and a 0; ends with a 0 for where
	ld xde,0
	ld de,(xhl+)
	cp de,0
	jr z,.frame
.letter:
	ld a,(xhl+)
	cp a,0
	jr z,.text
	extz wa
	ld (xde+),wa
	jr .letter

.frame:
	calr show
.ends:
	bit 6,(LCD_STATUS)
	jr nz,.ends
.blank:
	bit 6,(LCD_STATUS)
	jr z,.blank
	; The buttons newly down
	ld a,(PAD)
	and a,0x7f
	ld w,(HELD)
	ld (HELD),a
	cpl w
	and a,w
	jr z,.ends
	ld c,a
	ld b,(CHOSEN)
	bit 0,c
	jr z,.down
	dec 1,b
.down:
	bit 1,c
	jr z,.moved
	inc 1,b
.moved:
	cp b,0xff
	jr nz,.top
	ld b,6
.top:
	cp b,7
	jr ult,.choose
	ld b,0
.choose:
	ld (CHOSEN),b
	bit 6,c						; Option, or A on the last line: done
	jr nz,.set
	bit 4,c
	jr z,.change
	cp b,6
	jr z,.set
.change:
	cp b,6
	jr z,.frame
	ld a,c
	and a,0x18					; right or A: one up
	jr z,.less
	calr more
.less:
	ld a,c
	and a,0x24					; left or B: one down
	jr z,.frame
	calr less
	jr .frame

.set:
	calr fitDay
	ld a,(FIELDS)
	ld (KEPT_LANGUAGE),a
	ld (LANGUAGE),a
	ld.b (RTC_ON),0
	ld xhl,FIELDS + 1
	ld xde,RTC
	ld bc,5
	ldir
	ld.b (RTC + 5),0
	calr weekday
	ld (RTC + 6),a
	ld.b (RTC_ON),1
	; The screen as a program finds it
	ld xwa,0
	ld (WINDOW),xwa
	ld xhl,PLANE1
	ld bc,0x400
	calr clear
	ret

; The field B's place to XHL, its lowest value to D and highest to E
field:
	ld xwa,0
	ld a,b
	add a,a
	ld xhl,ranges
	ld de,(xhl+wa)
	ld a,b
	ld xhl,FIELDS
	add xhl,xwa
	ret
more:
	calr field
	ld a,(xhl)
	cp a,e
	jr z,.first
	add a,1
	daa a
	ld (xhl),a
	jrl fitDay
.first:
	ld (xhl),d
	jrl fitDay
less:
	calr field
	ld a,(xhl)
	cp a,d
	jr z,.last
	sub a,1
	daa a
	ld (xhl),a
	jrl fitDay
.last:
	ld (xhl),e
	jrl fitDay

ranges:							; highest, lowest: the language, year, month, day, hour, minute
	.db 0x01, 0x00, 0x99, 0x00, 0x12, 0x01, 0x31, 0x01, 0x23, 0x00, 0x59, 0x00

; The day brought into its month
fitDay:
	push xhl
	push wa
	calr monthDays
	cp a,(FIELDS + 3)
	jr uge,.fits
	ld (FIELDS + 3),a
.fits:
	pop wa
	pop xhl
	ret

; The chosen month's days, BCD, to A
monthDays:
	ld a,(FIELDS + 2)
	calr binary
	extz wa
	ld xhl,lengths - 1
	ld a,(xhl+wa)
	cp a,0x28
	ret nz
	calr leap
	ld a,0x28
	ret nz
	ld a,0x29
	ret
lengths:
	.db 0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31

; Z in a leap year: every fourth, from 1990 to 2089 (a year from 90 on is 19--)
leap:
	ld a,(FIELDS + 1)
	calr binary
	and a,3
	ret

; BCD A to binary
binary:
	push w
	ld w,a
	and w,0x0f
	srl 4,a
	push w
	ld w,a						; ten times it: 8 and 2
	sla 3,a
	add a,w
	add a,w
	pop w
	add a,w
	pop w
	ret

; The day of the week of the date chosen, 0 a Sunday, to A
weekday:
	push xbc
	push xde
	push xhl
	ld a,(FIELDS + 1)
	calr binary
	cp a,90
	jr uge,.last
	add a,100
.last:
	sub a,88					; the years since 1988, a leap year that began on a Friday
	extz wa
	ld bc,wa
	add wa,3					; a leap day for each fourth year gone by
	srl 2,wa
	add wa,bc					; 365 days are 52 weeks and 1 day
	ld de,wa
	calr leap
	ld b,0
	jr nz,.common
	ld b,1
.common:
	ld a,(FIELDS + 2)
	calr binary
	cp a,3
	jr uge,.after
	ld b,0
.after:
	extz wa
	ld xhl,monthStarts - 1
	ld a,(xhl+wa)
	add a,b						; this year's leap day, once it has gone by
	extz wa
	add de,wa
	ld a,(FIELDS + 3)
	calr binary
	extz wa
	add wa,de
	add wa,4					; the first of January 1988 was day 5
	div wa,7
	ld a,w
	pop xhl
	pop xde
	pop xbc
	ret
monthStarts:					; the days before each month, in weeks' remainders
	.db 0, 3, 3, 6, 1, 4, 6, 2, 5, 0, 3, 5

; The values and the cursor
.equ LINE	0x40
.equ TOP	PLANE1 + 4 * LINE + 4 * 2
.equ VALUES	TOP + 8 * 2
show:
	ld a,(FIELDS)
	ld xhl,english
	cp a,0
	jr nz,.name
	ld xhl,japanese
.name:
	ld xde,VALUES
	ld b,8
.letter:
	ld a,(xhl+)
	extz wa
	ld (xde+),wa
	djnz b,.letter
	ld xhl,FIELDS + 1
	ld xde,VALUES + LINE + 2 * LINE + 4
	ld a,(xhl)					; the century
	ld bc,0x3230				; "20"
	cp a,0x90
	jr ult,.century
	ld bc,0x3139				; "19"
.century:
	ld a,b
	extz wa
	ld (xde-4),wa
	ld a,c
	extz wa
	ld (xde-2),wa
	ld b,5
.value:
	ld a,(xhl)
	srl 4,a
	add a,'0'
	extz wa
	ld (xde),wa
	ld a,(xhl+)
	and a,0x0f
	add a,'0'
	extz wa
	ld (xde+2),wa
	add xde,2 * LINE
	cp b,5						; the lines after the year start two letters to the left
	jr nz,.next
	sub xde,4
.next:
	djnz b,.value
	; The cursor: an arrow on the chosen line, a blank on the others
	ld xde,TOP - 4
	ld b,0
.line:
	ld wa,' '
	cp b,(CHOSEN)
	jr nz,.mark
	ld wa,'>'
.mark:
	ld (xde),wa
	add xde,2 * LINE
	cp b,0
	jr nz,.no
	add xde,LINE
.no:
	inc 1,b
	cp b,7
	jr nz,.line
	ret

english:
	.db "English "
japanese:
	.db 0xc6, 0xce, 0xdd, 0xba, 0xde, 0x20, 0x20, 0x20
texts:
	.dw PLANE1 + LINE + 2 * 2
	.db "arqPCKT open BIOS", 0
	.dw TOP - 2
	.db "Language", 0
	.dw TOP + 3 * LINE - 2
	.db "Year", 0
	.dw TOP + 5 * LINE - 2
	.db "Month", 0
	.dw TOP + 7 * LINE - 2
	.db "Day", 0
	.dw TOP + 9 * LINE - 2
	.db "Hour", 0
	.dw TOP + 11 * LINE - 2
	.db "Minute", 0
	.dw TOP + 13 * LINE - 2
	.db "Start", 0
	.dw 0

font:
	.font ngpfont.txt

; ==== The tables the CPU and the programs go through

	.include "ngp-intro.s"
	.include "intro/ngp.s"

	.org 0xfff800
; 256 bytes that look random, for programs that take their random numbers from here (one reads 0xFFF800 on, by
; an index, and waits for a byte under a limit; all FF here, it waited for ever). Not the console's: an 8-bit
; Galois LFSR (taps B8) from 1, its 255 values in turn, then 0
randomBytes:
	.db 0x01, 0xb8, 0x5c, 0x2e, 0x17, 0xb3, 0xe1, 0xc8, 0x64, 0x32, 0x19, 0xb4, 0x5a, 0x2d, 0xae, 0x57
	.db 0x93, 0xf1, 0xc0, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x03, 0xb9, 0xe4, 0x72, 0x39, 0xa4, 0x52, 0x29
	.db 0xac, 0x56, 0x2b, 0xad, 0xee, 0x77, 0x83, 0xf9, 0xc4, 0x62, 0x31, 0xa0, 0x50, 0x28, 0x14, 0x0a
	.db 0x05, 0xba, 0x5d, 0x96, 0x4b, 0x9d, 0xf6, 0x7b, 0x85, 0xfa, 0x7d, 0x86, 0x43, 0x99, 0xf4, 0x7a
	.db 0x3d, 0xa6, 0x53, 0x91, 0xf0, 0x78, 0x3c, 0x1e, 0x0f, 0xbf, 0xe7, 0xcb, 0xdd, 0xd6, 0x6b, 0x8d
	.db 0xfe, 0x7f, 0x87, 0xfb, 0xc5, 0xda, 0x6d, 0x8e, 0x47, 0x9b, 0xf5, 0xc2, 0x61, 0x88, 0x44, 0x22
	.db 0x11, 0xb0, 0x58, 0x2c, 0x16, 0x0b, 0xbd, 0xe6, 0x73, 0x81, 0xf8, 0x7c, 0x3e, 0x1f, 0xb7, 0xe3
	.db 0xc9, 0xdc, 0x6e, 0x37, 0xa3, 0xe9, 0xcc, 0x66, 0x33, 0xa1, 0xe8, 0x74, 0x3a, 0x1d, 0xb6, 0x5b
	.db 0x95, 0xf2, 0x79, 0x84, 0x42, 0x21, 0xa8, 0x54, 0x2a, 0x15, 0xb2, 0x59, 0x94, 0x4a, 0x25, 0xaa
	.db 0x55, 0x92, 0x49, 0x9c, 0x4e, 0x27, 0xab, 0xed, 0xce, 0x67, 0x8b, 0xfd, 0xc6, 0x63, 0x89, 0xfc
	.db 0x7e, 0x3f, 0xa7, 0xeb, 0xcd, 0xde, 0x6f, 0x8f, 0xff, 0xc7, 0xdb, 0xd5, 0xd2, 0x69, 0x8c, 0x46
	.db 0x23, 0xa9, 0xec, 0x76, 0x3b, 0xa5, 0xea, 0x75, 0x82, 0x41, 0x98, 0x4c, 0x26, 0x13, 0xb1, 0xe0
	.db 0x70, 0x38, 0x1c, 0x0e, 0x07, 0xbb, 0xe5, 0xca, 0x65, 0x8a, 0x45, 0x9a, 0x4d, 0x9e, 0x4f, 0x9f
	.db 0xf7, 0xc3, 0xd9, 0xd4, 0x6a, 0x35, 0xa2, 0x51, 0x90, 0x48, 0x24, 0x12, 0x09, 0xbc, 0x5e, 0x2f
	.db 0xaf, 0xef, 0xcf, 0xdf, 0xd7, 0xd3, 0xd1, 0xd0, 0x68, 0x34, 0x1a, 0x0d, 0xbe, 0x5f, 0x97, 0xf3
	.db 0xc1, 0xd8, 0x6c, 0x36, 0x1b, 0xb5, 0xe2, 0x71, 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x00

	.org 0xfffe00
calls:
	.dl shutdown, clockGear, rtcGet, none, levelSet, fontSet, flashWrite, flashEraseAll
	.dl flashErase, alarmSet, none, alarmDownSet, none, flashProtect, modeSet, none
	.dl comInit, comSendStart, comReceiveStart, comCreate, comGet, comOnRts, comOffRts, comSendStatus
	.dl comReceiveStatus, comCreateBuffer, comGetBuffer
callsEnd:
	.fill (0xffff00 - callsEnd) / 4 * 4, 0

	.org 0xffff00
	.dl reset, call, off, swi3, swi4, swi5, swi6, off	; reset and swi 0, swi 1, an instruction there isn't, swi 3-7
	.dl powerKey, off, alarm, blank, z80, nothing, nothing, nothing
	.dl timer0, timer1, timer2, timer3, nothing, nothing, nothing, nothing
	.dl byteIn, byteOut, nothing, nothing, nothing, dma0, dma1, dma2
	.dl dma3
