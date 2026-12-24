; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; The WonderSwan Color's and SwanCrystal's open boot ROM: 8 KiB at FE000

.equ SIZE	0x2000
.equ SEG	0xfe00
	.include "intro/wsc.s"
	.include "ws-intro.s"

; The step's ten colours, from CS:SI: palette 0's four, the shapes', and three each for 4 and 5, the text's
palette:
	mov di, 0xfe00
	mov cx, 4
	call .some
	mov di, 0xfe00 + 4 * 32 + 2
	mov cx, 3
	call .some
	mov di, 0xfe00 + 5 * 32 + 2
	mov cx, 3
.some:
	cs_lodsw
	stosw
	loop .some
	ret
