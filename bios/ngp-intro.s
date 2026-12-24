; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later
;
; The opening: ARQNGP, or ARQNGPC on a Color, fading in on two long diamonds that turn together as a chord
; arrives, then "Open BIOS" in bands from left to right, and all of it fading (bios/intro/make.py works out each
; frame; this plays them). A button newly pressed ends it. Skipped where the core sets INTRO_SKIP (Fast Boot), and when a game is resumed. It
; leaves the display, the sound chip and the RAM it used as it found them, so a game starts the same either way.

.equ INTRO_SKIP	0xfffef0	; 1: no opening (the core sets it)
.equ GLOW	0x4000	; what this frame's lit like: the shapes' level, each band's, a spare byte,
.equ NAME_COLOURS	GLOW + 2 + BANDS	; the name's three colours, a word each,
.equ NAME_SHADES	NAME_COLOURS + 6		; and its three shades, with a spare
.equ GLOW_SIZE	BANDS + 12
; the buttons held, by the last frame: one newly down ends the opening
.equ INTRO_HELD	GLOW + GLOW_SIZE
.equ AREA_TILES	AREA_ROWS * 20
.equ NAME_TILE	1 + AREA_TILES	; where the name's tiles go, then "Open BIOS"'s
.equ SUB_TILE	NAME_TILE + 14 * 3
.equ SCR2_MAP	0x9800
.equ SCR1_COLOURS	COLOURS + 0x80
.equ SCR2_COLOURS	COLOURS + 0x100
.equ BACK_COLOUR	COLOURS + 0x1e0
.equ WINDOW_COLOUR	COLOURS + 0x1f0

intro:
	cp.b (INTRO_SKIP),0
	ret nz
	cp.b (RESUME),0xa5			; a game that asked to be resumed: straight back to it
	ret z
	; The whole screen shown, and a Color as one (display left the window shut, and quiet the Color as a Pocket)
	ld.b (WINDOW + 2),160
	ld.b (WINDOW + 3),152
	ld.b (LCD_MODE),0
	; The shapes' tiles in the area, the name's in the middle of it
	ld xhl,TILES
	ld bc,0x1000
	calr clear					; (the font's, which display loads again after)
	ld xhl,SCR2_MAP + AREA_TOP * 64
	ld wa,1
	ld d,AREA_ROWS
.mapRow:
	ld e,20
.mapTile:
	ld (xhl+),wa
	inc 1,wa
	dec 1,e
	jr nz,.mapTile
	add xhl,24
	dec 1,d
	jr nz,.mapRow
	bit 4,(MODEL)
	jr z,.mono
	lda xix,introNameColour
	ld xhl,PLANE1 + NAME_COLOUR_Y * 64 + NAME_COLOUR_X * 2
	ld bc,NAME_COLOUR_W << 8 | NAME_COLOUR_H
	ld xde,introColours + 12		; the background
	ld wa,(xde)
	ld (BACK_COLOUR),wa
	jr .name
.mono:
	lda xix,introNameMono
	ld xhl,PLANE1 + NAME_MONO_Y * 64 + NAME_MONO_X * 2
	ld bc,NAME_MONO_W << 8 | NAME_MONO_H
	ld a,(introShades + 6)
	or a,0x80
	ld (BACK),a
.name:
	; The name's tiles from XIX (as many as the longer name has), and B wide and C high at XHL on the front plane
	push bc
	push xhl
	ld xde,TILES + NAME_TILE * 16
	ld bc,14 * 3 * 8
	ld xhl,xix
	ldir.w
	pop xhl
	pop bc
	ld wa,NAME_TILE
.nameRow:
	push xhl
	ld e,b
.nameTile:
	ld (xhl+),wa
	inc 1,wa
	dec 1,e
	jr nz,.nameTile
	pop xhl
	add xhl,64
	dec 1,c
	jr nz,.nameRow
	; "Open BIOS"'s tiles; its map is written each frame, a band at a time
	lda xhl,introSub
	ld xde,TILES + SUB_TILE * 16
	ld bc,SUB_W * SUB_H * 8
	ldir.w
	ld.b (PSG_ON),0x55
	; Each frame: wait for the blank, then its colours, the sound chip's writes,
	; "Open BIOS"'s map, and the next shapes
	ld a,(PAD)
	ld (INTRO_HELD),a
	lda xiy,introFrames
	ld bc,INTRO_FRAMES
.frame:
	push bc
	calr blankStart
	ld.b (WDCR),WATCHDOG_FED
	ld xde,GLOW
	ld bc,GLOW_SIZE
	ld xhl,xiy
	ldir
	ld xiy,xhl
	calr introColour
	calr introBands
	ld b,(xiy+)					; the sound chip's writes
	cp b,0
	jr z,.quiet
.psg:
	ld a,(xiy+)
	ld c,(xiy+)
	cp a,0
	jr nz,.right
	ld (PSG_RIGHT + 1),c		; (the left port has the pitches)
	jr .written
.right:
	ld (PSG_RIGHT),c
.written:
	djnz b,.psg
.quiet:
	ld a,(xiy+)
	cp a,0
	jr z,.still
	calr drawShapes
.still:
	pop bc
	ld a,(PAD)
	and a,0x7f
	ld w,(INTRO_HELD)
	ld (INTRO_HELD),a
	cpl w
	and a,w
	jr nz,.over
	dec 1,bc					; (which leaves the flags)
	cp bc,0
	jrl nz,.frame
.over:
	; As it was: the sound chip's pitches 0, then its voices silent (as quiet leaves it, in the same order), the RAM
	; it used clear, and the display as display leaves it, but black until the game starts (introEnd)
	ld a,0xc0
	ld b,3
.pitches:
	ld (PSG_RIGHT + 1),a
	ld.b (PSG_RIGHT + 1),0
	sub a,0x20
	djnz b,.pitches
	ld a,0x9f
.silence:
	ld (PSG_RIGHT),a
	ld (PSG_RIGHT + 1),a
	add a,0x20
	jr nc,.silence
	ld.b (PSG_ON),0xaa
	ld xhl,GLOW
	ld bc,GLOW_SIZE / 2
	calr clear
	ld xwa,0
	ld (WINDOW),xwa
	ld xwa1,xwa					; (bank 1, which drawShapes uses)
	ld xbc1,xwa
	ld xde1,xwa
	ld xhl1,xwa
	ld.b (LCD_CTRL),7
	ld.w (WINDOW_COLOUR),0
	calr display				; (the Color's palettes are written the same in either mode)
	ld.w (WINDOW_COLOUR),0
	ld.b (LCD_CTRL),7
	bit 4,(MODEL)
	ret z
	ld.b (LCD_CTRL),0
	ld.b (LCD_MODE),0x80
	ret

; The shut window's colour back to white, as display leaves it
introEnd:
	ld.b (LCD_CTRL),0
	bit 4,(MODEL)
	ret z
	ld.w (WINDOW_COLOUR),0xfff
	ret

; Until the vertical blank starts
blankStart:
	bit 6,(LCD_STATUS)
	jr nz,blankStart
.wait:
	bit 6,(LCD_STATUS)
	jr z,.wait
	ret

; This frame's colours, from its levels: the shapes', the name's and each band's
introColour:
	bit 4,(MODEL)
	jrl z,.shades
	lda xix,introColours
	ld xhl,SCR2_COLOURS + 2
	ld c,(GLOW)
	calr .three
	ld xwa,(NAME_COLOURS)
	ld (SCR1_COLOURS + 2),xwa
	ld wa,(NAME_COLOURS + 4)
	ld (SCR1_COLOURS + 6),wa
	ld xde,GLOW + 1
	ld b,BANDS
	ld xhl,SCR1_COLOURS + 10
.band:
	push xix
	ld c,(xde+)
	calr .three
	pop xix
	add xhl,2
	djnz b,.band
	ret
.three:							; three colours from XIX, at level C, to (XHL+)
	push bc
	ld b,3
.colour:
	ld wa,(xix+)
	calr scaleColour
	ld (xhl+),wa
	djnz b,.colour
	pop bc
	ret
.shades:
	lda xix,introShades
	ld xhl,SHADES + 0x11			; the back plane's first palette
	ld c,(GLOW)
	calr .threeShades
	ld xhl,SHADES + 0x09			; the front's first, the name's
	ld a,(NAME_SHADES)
	ld (xhl+),a
	ld a,(NAME_SHADES + 1)
	ld (xhl+),a
	ld a,(NAME_SHADES + 2)
	ld (xhl),a
	ld xhl,SHADES + 0x0d			; and its second, "Open BIOS"'s
	ld c,(GLOW + 1)
.threeShades:
	ld b,3
.shade:
	ld a,(xix+)
	calr scaleShade
	ld (xhl+),a
	djnz b,.shade
	ret

; WA's three 4-bit parts each times C / 64, none over 15
scaleColour:
	push xbc
	push xde
	push xhl
	ld de,wa
	ld hl,0
	ld b,3
.part:
	ld a,e
	and a,15
	mul wa,c
	add wa,32
	srl 6,wa
	cp wa,15
	jr ule,.fits
	ld wa,15
.fits:
	srl 4,hl
	sll 8,wa
	or hl,wa
	srl 4,de
	djnz b,.part
	ld wa,hl
	pop xhl
	pop xde
	pop xbc
	ret

; A's shade (0 white, 7 black) faded from black by C / 64
scaleShade:
	push bc
	ld b,a
	ld a,7
	sub a,b
	mul wa,c
	add wa,32
	srl 6,wa
	cp wa,7
	jr ule,.fits
	ld wa,7
.fits:
	ld b,a
	ld a,7
	sub a,b
	pop bc
	ret

; "Open BIOS"'s map: each band's column of tiles there once it has started to show, blank before (each band its
; own palette on the Color, faded with it; the black-and-white one's second palette)
introBands:
	ld xhl,PLANE1 + SUB_Y * 64 + SUB_X * 2
	ld xde,GLOW + 1
	ld wa,SUB_TILE
	ld b,0						; the column
.column:
	ld c,(xde+)
	push xde
	push xhl
	push wa
	ld d,SUB_H
.cell:
	cp c,0
	jr z,.blank
	push wa
	ld e,b						; the band's palette (code b + 1, and the second black-and-white one)
	inc 1,e
	sll 1,e
	or e,0x20
	or w,e
	ld (xhl),wa
	pop wa
	jr .next
.blank:
	ld.w (xhl),0
.next:
	add xhl,64
	add wa,SUB_W
	dec 1,d
	jr nz,.cell
	pop wa
	pop xhl
	pop xde
	inc 1,wa
	add xhl,2
	inc 1,b
	cp b,SUB_W
	jr nz,.column
	ret

; The shapes' changes since they were last drawn, from XIY, a line at a time: 0xff for a line that hasn't changed;
; or where shape A starts and ends on it and where B does (dots, 0-160), then its runs of tile words to draw again,
; each the first's column in the top 5 bits and how many less one, and 0xff. A dot is 1 where only A is, 2 only B,
; 3 both. A word is four entries of introEdges, xored: from a shape's start on, and from its end on.
drawShapes:
	ld xiz,xiy
	ld xhl,TILES + 16
	ld xhl1,xhl					; the line's first word (bank 1 has what the main one has no room for)
	ld a,AREA_ROWS
	ld c1,a						; the tile rows left
.row:
	ld a,8
	ld b1,a						; its lines
.line:
	ld a,(xiz+)
	cp a,0xff
	jr z,.next
	extz wa
	ld bc,wa
	ld a,(xiz+)
	extz wa
	ld de,wa
	ld a,(xiz+)
	extz wa
	add wa,EDGES_B / 2
	add wa,wa
	ld wa1,wa
	ld a,(xiz+)
	extz wa
	add wa,EDGES_B / 2
	add wa,wa
	add bc,bc
	add de,de
.run:
	ld l,(xiz+)
	cp l,0xff
	jr z,.next
	ld h,l
	and h,7
	inc 1,h
	ld d1,h
	and l,0xf8
	extz hl
	add hl,hl					; the column's 16 bytes a tile, and as many back in the edges
	extz xhl
	ld xix,introEdges + 320
	sub xix,xhl
	ld xiy,xhl1
	add xiy,xhl
.word:
	ld hl,(xix+bc)
	xor hl,(xix+de)
	xor hl,(xix+wa1)
	xor hl,(xix+wa)
	ld (xiy),hl
	lda xix,(xix-16)
	lda xiy,(xiy+16)
	djnz d1,.word
	jr .run
.next:
	add xhl1,2
	dec 1,b1
	jrl nz,.line
	add xhl1,20 * 16 - 16
	dec 1,c1
	jrl nz,.row
	ld xiy,xiz
	ret
