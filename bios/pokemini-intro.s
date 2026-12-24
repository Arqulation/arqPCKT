; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later
;
; The opening: ARQPK on two flat slabs that turn together as a chord arrives, light where they overlap, then "Open
; BIOS" from left to right, and all of it fading (bios/intro/make.py has the numbers). It runs before anything else
; at a cold start, so the counters and settings a program finds start after it, and leaves the RAM clear and the
; timers it used at 0. A key newly pressed ends it. The core sets INTRO_SKIP to go without (Fast Boot).

.equ INTRO_SKIP	0x0ffe
.equ TMR256_CNT	0x41		; 256 a second
; A structure of 8 bytes for each of the screen's columns: the rows shape A starts and ends at, and B, then the name's
; two bytes there once it shows, and two zeros for the pages without it
.equ COLUMNS	0x1000
.equ COLUMNS_END	COLUMNS + 96 * 8
.equ SONG	COLUMNS_END		; where the song is,
.equ SONG_LEFT	SONG + 2	; the 32nds of a second left of its step,
.equ SONG_NOTE	SONG + 3	; which of its notes sounds,
.equ SONG_TICK	SONG + 4	; and when that was looked at last
.equ FRAME_TICK	SONG + 5	; when the last frame was due
.equ SHOWN	SONG + 6		; the columns of the name, then of "Open BIOS", there are
.equ LINE_STEP	SONG + 8	; an edge's step a column
.equ KEYS_HELD	SONG + 10	; the keys held when last looked at,
.equ KEYS_NEW	SONG + 11	; and those pressed since the opening started: any ends it
.equ INTRO_END	SONG + 12

intro:
	ld a, [INTRO_SKIP]
	cp a, #0
	jrs z, .play
	ret
.play:
	carl quiet
	and [br:SYS_CTRL1], #0x03	; the contrast from nothing
	carl lcdSetUp
	ld [br:TMR256], #1
	ld [br:TMR3_SCALE], #0x09	; timer 3 at 500 kHz, 16 bits
	ld [br:TMR_OSC], #0x20
	ld hl, #introSong - 8
	ld [SONG], hl
	ld a, #1
	ld [SONG_LEFT], a
	ld a, #0xaf					; the display on
	ld [br:LCD_CTRL], a
	ld a, [br:KEY_PAD]
	cpl a
	ld [KEYS_HELD], a
	ld iy, #introSlabs
	ld b, #PM_FRAMES
.turn:							; the slabs turning, the picture darkening, the name coming in
	push b
	carl slabs
	carl nameMore
	carl nameMore
	push iy
	carl draw
	pop iy
	carl brighter
	carl frame
	pop b
	jrl nz, .over
	djr nz, .turn
	ld b, #21					; "Open BIOS", three columns a frame
.reveal:
	push b
	carl subMore
	carl frame
	pop b
	jrl nz, .over
	djr nz, .reveal
	ld b, #30
.hold:
	push b
	carl frame
	pop b
	jrl nz, .over
	djr nz, .hold
	ld b, #16					; and it fades
.fade:
	push b
	ld a, [br:SYS_CTRL1]
	sub a, #8
	ld [br:SYS_CTRL1], a
	carl contrastOut
	carl frame
	pop b
	jrl nz, .over
	djr nz, .fade
.over:
	ld [br:LCD_CTRL], #0xae		; the display off, and time for its dots to turn; the timer as it was; the RAM clear
	carl frame
	ld a, #0
	ld b, #6
	ld ix, #0x2000 + TMR3_CTRL + 2
.timer:
	ld [ix], a
	inc ix
	djr nz, .timer
	ld [br:TMR3_CTRL], #0x82
	ld [br:TMR3_CTRL], a
	ld [br:TMR256], a
	ld ix, #COLUMNS
.clear:
	ld [ix], a
	inc ix
	cp ix, #INTRO_END
	jrs nz, .clear
	ret

; The contrast up a step, to the middle
brighter:
	ld a, [br:SYS_CTRL1]
	cp a, #CONTRAST*4
	jrs nc, .there
	add a, #8
	ld [br:SYS_CTRL1], a
	jrl contrastOut
.there:
	ret

; Until the next frame's time, 18 a second, the song going on; Z clear once a key has been pressed
frame:
	carl song
	ld a, [br:KEY_PAD]			; (a 0 for each held; the top one is the power key)
	cpl a
	and a, #0x7f
	ld b, a
	ld a, [KEYS_HELD]
	cpl a
	and a, b
	push a
	ld a, b
	ld [KEYS_HELD], a
	pop a
	ld b, a
	ld a, [KEYS_NEW]
	or a, b
	ld [KEYS_NEW], a
	ld a, [FRAME_TICK]
	ld b, a
	ld a, [br:TMR256_CNT]
	sub a, b
	cp a, #14
	jrs c, frame
	ld a, [br:TMR256_CNT]
	ld [FRAME_TICK], a
	ld a, [KEYS_NEW]
	cp a, #0
	ret

; The song: the next of the step's three notes each 64th of a second, and the next step when its time is up. Called
; often: between frames, and between a frame's pages
song:
	ld a, [SONG_TICK]
	ld b, a
	ld a, [br:TMR256_CNT]
	sub a, b
	cp a, #4
	jrs nc, .due
	ret
.due:
	push ix
	push hl
	ld a, b
	add a, #4
	ld [SONG_TICK], a
	ld ix, [SONG]
	and a, #7
	jrs nz, .note				; (a step's time is counted each other note)
	ld a, [SONG_LEFT]
	dec a
	ld [SONG_LEFT], a
	jrs nz, .note
	add ix, #8
	ld [SONG], ix
	ld a, [ix]
	ld [SONG_LEFT], a
	ld a, [ix+1]
	ld [br:AUD_VOL], a
.note:
	ld a, [SONG_NOTE]
	add a, #2
	cp a, #6
	jrs c, .which
	ld a, #0
.which:
	ld [SONG_NOTE], a
	add a, #2
	ld l, a
	ld a, [ix+l]
	inc l
	ld b, [ix+l]
	ld [br:TMR3_CTRL + 2], a	; the preset, and half of it the pivot
	ld [br:TMR3_CTRL + 3], b
	push a
	ld a, b
	srl a
	ld [br:TMR3_CTRL + 5], a
	pop a
	rr a
	ld [br:TMR3_CTRL + 4], a
	ld [br:TMR3_CTRL], #0x84	; (it reloads when it next runs out, so no click)
	pop hl
	pop ix
	ret

; The columns' rows of the two slabs, from the frame at IY, moving it on
slabs:
	ld a, #0					; none, but where A is
	ld b, #96
	ld ix, #COLUMNS
.none:
	ld [ix], a
	ld [ix+1], a
	ld [ix+2], a
	ld [ix+3], a
	add ix, #8
	djr nz, .none
	carl song
	ld l, [iy]
	inc iy
	ld h, #0
	push hl
	ld ix, #COLUMNS
	carl edges
	pop hl
	ld ix, #COLUMNS + 1
	carl edges
	; B: A's rows from the other side, each counted from the bottom
	ld ix, #COLUMNS
	ld hl, #COLUMNS_END - 8
	ld b, #96
.other:
	push b
	ld a, [hl]
	ld b, a
	inc hl
	ld a, [hl]
	dec hl
	cp a, b
	jrs z, .nothing				; (A isn't in this one)
	ld a, #PM_TURN
	sub a, b
	ld [ix+3], a
	inc hl
	ld b, [hl]
	dec hl
	ld a, #PM_TURN
	sub a, b
	ld [ix+2], a
.nothing:
	pop b
	add ix, #8
	sub hl, #8
	djr nz, .other
	jrl song

; One edge, its two lines at IY, to IX's byte of each column from column HL on
edges:
	add hl, hl
	add hl, hl
	add hl, hl
	add ix, hl
	carl .line
.line:
	ld b, [iy]
	inc iy
	ld hl, [iy]
	inc iy
	inc iy
	push b
	ld ba, [iy]
	inc iy
	inc iy
	ld [LINE_STEP], ba
	pop b
	ld a, b
	cp a, #0
	jrs z, .end
.column:
	push b
	ld a, h						; clipped to the shapes' rows: a line can start above them
	cp a, #0xc0
	jrs c, .in
	ld a, #0
.in:
	ld [ix], a
	ld ba, [LINE_STEP]
	add hl, ba
	add ix, #8
	pop b
	djr nz, .column
.end:
	ret

; The next column of the name, if there is one, to its place among the columns
nameMore:
	ld a, [SHOWN]
	cp a, #introName_W
	jrs nc, .all
	ld l, a
	ld h, #0
	inc a
	ld [SHOWN], a
	push hl
	add hl, hl
	add hl, hl
	add hl, hl
	ld ix, #COLUMNS + introName_X * 8 + 4
	add ix, hl
	pop hl
	add hl, #introName
	ld a, [hl]
	ld [ix], a
	add hl, #introName_W
	ld a, [hl]
	ld [ix+1], a
.all:
	ret

; The top five pages, to the display: a dot is dark where one slab is and not the other, and the name turns it over
draw:
	ld iy, #introMask
	ld h, #6					; which of the columns' name bytes: a zero, on the pages without it
	ld a, #0xb0
.page:
	push a
	ld [br:LCD_CTRL], a
	ld [br:LCD_CTRL], #0x00
	ld [br:LCD_CTRL], #0x10
	and a, #7
	ld h, #4
	cp a, #2
	jrs z, .named
	ld h, #5
	cp a, #3
	jrs z, .named
	ld h, #6
.named:
	ld ix, #COLUMNS
	ld b, #96
.column:
	ld l, [ix+0]
	ld a, [iy+l]
	ld l, [ix+1]
	xor a, [iy+l]
	ld l, [ix+2]
	xor a, [iy+l]
	ld l, [ix+3]
	xor a, [iy+l]
	ld l, h
	xor a, [ix+l]
	ld [br:LCD_DATA], a
	add ix, #8
	djr nz, .column
	carl song
	sub iy, #8
	pop a
	inc a
	cp a, #0xb5
	jrs nz, .page
	ret

; Three more columns of "Open BIOS"
subMore:
	ld b, #3
.column:
	push b
	ld a, [SHOWN + 1]
	cp a, #introSub_W
	jrs nc, .all
	ld l, a
	ld h, #0
	inc a
	ld [SHOWN + 1], a
	add hl, #introSub
	ld a, [hl]
	ld b, #0xb6
	carl .put
	add hl, #introSub_W
	ld a, [hl]
	ld b, #0xb7
	carl .put
.all:
	pop b
	djr nz, .column
	ret
.put:							; A on page B, in column SHOWN + 1's place
	ld [br:LCD_CTRL], b
	push a
	ld a, [SHOWN + 1]
	add a, #introSub_X - 1
	ld b, a
	and a, #0x0f
	ld [br:LCD_CTRL], a
	ld a, b
	swap a
	and a, #0x0f
	or a, #0x10
	ld [br:LCD_CTRL], a
	pop a
	ld [br:LCD_DATA], a
	ret

; A page's dots from the row Y on, at introMask + Y - 8 * the page
	.fill 32, 0xff
introMask:
	.db 0xff, 0xfe, 0xfc, 0xf8, 0xf0, 0xe0, 0xc0, 0x80
	.fill 41, 0
