; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later
;
; The WonderSwans' open boot ROM: the opening, and nothing else. ARQWS, or ARQWSC on a Color, fades in on two flat
; slabs that turn together as a chord arrives, then "Open BIOS" from left to right, and all of it fades
; (bios/intro/make.py works out each step; this plays them). A button newly pressed ends it. Then it locks itself out, as a boot ROM does by setting
; HW_FLAGS bit 0, and the core, which knows this boot ROM for its own, starts the game as it does without one
; (src/ws/ws.c's handOver), so a game finds the same console either way.
;
; ws.s and wsc.s set SIZE, SEG and COLOUR and include this and their data. RAM is reached through DS, ES and SS, all
; 0, and the ROM through CS.

.equ LCD_LINE	0x02
.equ BLANK	144			; the line the vertical blank starts on

.equ LINE_Y	0x0040		; the line's middle, in 16ths of a dot from the top of the shapes' area
.equ LEFT	0x0042		; what of the line is in the shape: the first and last 16ths
.equ RIGHT	0x0044
.equ LINES	0x0046		; the lines left
.equ SUB_COLUMN	0x0048
.equ TOP	0x0056		; the shape's highest and lowest corners
.equ BOTTOM	0x0058
.equ SHAPE	0x004a		; the step's shapes: A's middle from the logo's, and two of its corners from its own
.equ KEYS	0x005a		; the buttons held when last looked at
.equ CORNERS	0x0060	; a shape's corners, the first again last
.equ MASKS	0x0100		; a byte's dots from N - 224 on, N 0 to 448
.equ SPANS	0x0300		; where each line's A starts and ends as drawn, then its B
.equ WAVES	0x0480
.equ STACK	0x0800
.equ MAP1	0x0800
.equ MAP2	0x1000
.equ TILES	0x2000
.equ NAME_TILE	1 + AREA_ROWS * 28
.equ SUB_TILE	NAME_TILE + NAME_W * NAME_H

	.org SIZE - 16
	jmpf SEG, start

	.org 0
start:
	cli
	cld
	xor ax, ax
	mov ds, ax
	mov es, ax
	mov ss, ax
	mov sp, STACK
	out 0x00, al
	xor di, di
	mov cx, 0x2000
	rep_stosw
	mov di, MASKS
	mov al, 0xff
	mov cx, 225
	rep_stosb
.mask:
	shr al, 1
	stosb
	jnz .mask
	; The tiles: the area's are drawn as it goes; the name's and "Open BIOS"'s
	push ds
	mov ax, cs
	mov ds, ax
	mov si, introName
	mov di, TILES + NAME_TILE * 16
	mov cx, (NAME_W * NAME_H + SUB_W * SUB_H) * 8
	rep_movsw
	mov dl, 3					; the three voices' waves
	mov di, WAVES
.wave:
	mov si, introWave
	mov cx, 8
	rep_movsw
	dec dl
	jnz .wave
	pop ds
	; The maps: the shapes' area behind, palette 0, and the name in front, palette 4 (whose colour 0 is clear)
	mov di, MAP1 + AREA_TOP * 64
	mov ax, 1
	mov dx, AREA_ROWS << 8 | 28
	call block
	mov di, MAP2				; (its empty places palette 4 too, to see through)
	mov ax, 4 << 9
	mov cx, 0x400
	rep_stosw
	mov di, MAP2 + NAME_Y * 64 + NAME_X * 2
	mov ax, 4 << 9 | NAME_TILE
	mov dx, NAME_H << 8 | NAME_W
	call block
	mov si, introPorts
.port:
	cs_lodsw
	or al, al
	jz .ports
	mov dl, al
	xor dh, dh
	mov al, ah
	out dx, al
	jr .port
.ports:
	mov si, introSteps
	call palette
	mov al, 3
	out 0x00, al				; both screens
	mov al, 1
	out 0x14, al				; and the LCD
	call keys

.step:
	mov cx, STEP_FRAMES
.frame:
	in al, LCD_LINE
	cmp al, BLANK
	je .frame
.wait:
	in al, LCD_LINE
	cmp al, BLANK
	jne .wait
	call keys					; a button newly pressed ends it
	jnz .end
	loop .frame
	cs_lodsb					; what the step has: bit 0 colours, 1 shapes, 2 another column of "Open BIOS", and
	mov bl, al					; from bit 3 how many ports to write
	cmp al, 0xff
	je .end
	mov cl, al
	shr cl, 3
	xor ch, ch
	jcxz .quiet
	xor dh, dh
.sound:
	cs_lodsw
	mov dl, al
	mov al, ah
	out dx, al
	loop .sound
.quiet:
	test bl, 1
	jz .same
	call palette
.same:
	test bl, 4
	jz .noColumn
	call column
.noColumn:
	test bl, 2
	jz .step
	mov di, SHAPE
	mov cx, 6
.shape:
	cs_lodsw
	stosw
	loop .shape
	push si
	xor dx, dx					; A, in the tiles' first plane
	call shape
	neg.w [SHAPE]				; B, the other side of the middle, in the second
	neg.w [SHAPE + 2]
	mov dx, 1
	call shape
	pop si
	jmp .step

.end:
	mov al, 1
	out 0xa0, al
.stay:
	jr .stay

; The buttons, a row at a time: Z clear if one is down that wasn't
keys:
	xor bx, bx
	mov al, 0x10
.row:
	mov ah, al
	out 0xb5, al
	in al, 0xb5
	and al, 0x0f
	shl bx, 4
	or bl, al
	mov al, ah
	shl al, 1
	jns .row
	xor al, al
	out 0xb5, al
	mov ax, [KEYS]
	mov [KEYS], bx
	not ax
	and ax, bx
	ret

; Tiles from AX on, DL by DH of them, to the map at DI
block:
	xor ch, ch
.row:
	mov cl, dl
	push di
.tile:
	stosw
	inc ax
	loop .tile
	pop di
	add di, 64
	dec dh
	jnz .row
	ret

; The next column of "Open BIOS"
column:
	mov di, [SUB_COLUMN]
	inc.w [SUB_COLUMN]
	mov ax, di
	add ax, 5 << 9 | SUB_TILE
	shl di, 1
	add di, MAP2 + SUB_Y * 64 + SUB_X * 2
	mov cx, SUB_H
.row:
	mov [di], ax
	add di, 64
	add ax, SUB_W
	loop .row
	ret

; A shape at the middle plus SHAPE's first two words, into plane DX of the area's tiles: only the bytes that change
shape:
	mov ax, [SHAPE]
	add ax, MIDDLE_X
	mov bx, [SHAPE + 2]
	add bx, MIDDLE_Y
	mov di, CORNERS
	mov si, SHAPE + 4
	mov cx, 2
.corner:						; the middle and each of the two corners, then the middle less each
	mov bp, ax
	add bp, [si]
	mov [di], bp
	mov [di + 16], bp
	mov bp, bx
	add bp, [si + 2]
	mov [di + 2], bp
	mov [di + 18], bp
	mov bp, ax
	sub bp, [si]
	mov [di + 8], bp
	mov bp, bx
	sub bp, [si + 2]
	mov [di + 10], bp
	add si, 4
	add di, 4
	loop .corner
	mov si, CORNERS + 2
	mov ax, [si]
	mov bx, ax
	mov cx, 3
.reach:
	add si, 4
	cmp ax, [si]
	jle .notTop
	mov ax, [si]
.notTop:
	cmp bx, [si]
	jge .notBottom
	mov bx, [si]
.notBottom:
	loop .reach
	mov [TOP], ax
	mov [BOTTOM], bx
	mov di, TILES + 16
	add di, dx
	mov bx, SPANS
	add bx, dx
	add bx, dx
	mov.w [LINE_Y], 8
	mov.w [LINES], AREA_ROWS * 8
.line:
	mov dx, [LINE_Y]
	xor ax, ax
	cmp dx, [TOP]				; (a line it doesn't reach is empty with no more ado)
	jl .known
	cmp dx, [BOTTOM]
	jge .known
	call span
.known:
	cmp ax, [bx]
	je .same
	xchg ax, [bx]
	push ax
	mov ah, [bx]				; where it starts, before and now
	call bytes
	pop ax
	mov al, ah					; and where it ends
	mov ah, [bx + 1]
	call bytes
.same:
	add bx, 4
	add di, 2
	add.w [LINE_Y], 16
	dec.w [LINES]
	jz .done
	test.w [LINES], 7
	jnz .line
	add di, 28 * 16 - 16
	jr .line
.done:
	ret

; The line at DI's bytes from the one with dot AL to the one with dot AH (either way round), from its span at BX
bytes:
	cmp al, ah
	je .none
	jb .order
	xchg al, ah
.order:
	push bx
	push di
	mov cl, ah
	shr cl, 3
	cmp cl, 27
	jbe .in
	mov cl, 27
.in:
	shr al, 3
	sub cl, al
	jb .out						; (past the right side)
	inc cl
	xor ch, ch
	xor ah, ah
	shl ax, 3					; the first byte's dot
	mov dx, MASKS + 224
	sub dx, ax
	add ax, ax
	add di, ax
	xor ah, ah
	mov al, [bx]
	mov si, ax
	add si, dx
	mov al, [bx + 1]
	mov bx, ax
	add bx, dx
.byte:
	mov al, [si]				; the dots from where it starts, but those from where it ends
	xor al, [bx]
	mov [di], al
	add di, 16
	sub si, 8
	sub bx, 8
	loop .byte
.out:
	pop di
	pop bx
.none:
	ret

; AL the first dot of the line in the shape, AH the one after its last; both 0 if there's none
span:
	mov.w [LEFT], 0x7fff
	mov.w [RIGHT], 0x8000
	mov si, CORNERS
	mov bp, 4
.edge:							; where the side from SI to SI + 4 crosses the line
	mov ax, [si + 2]
	mov cx, [si + 6]
	mov dx, [LINE_Y]
	cmp ax, cx
	je .next
	jg .up
	cmp dx, ax
	jl .next
	cmp dx, cx
	jge .next
	jr .cross
.up:
	cmp dx, cx
	jl .next
	cmp dx, ax
	jge .next
.cross:
	sub dx, ax
	sub cx, ax
	mov ax, [si + 4]
	sub ax, [si]
	imul dx
	idiv cx
	add ax, [si]
	cmp ax, [LEFT]
	jge .notLeft
	mov [LEFT], ax
.notLeft:
	cmp ax, [RIGHT]
	jle .next
	mov [RIGHT], ax
.next:
	add si, 4
	dec bp
	jnz .edge
	mov ax, [RIGHT]
	cmp ax, [LEFT]
	jl .empty
	call dot
	mov dh, al
	mov ax, [LEFT]
	call dot
	mov ah, dh
	ret
.empty:
	xor ax, ax
	ret
dot:							; the first dot whose middle is at or after AX 16ths, 0-224
	add ax, 7
	sar ax, 4
	jns .notBefore
	xor ax, ax
.notBefore:
	cmp ax, 224
	jle .notAfter
	mov ax, 224
.notAfter:
	ret
