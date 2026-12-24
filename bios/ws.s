; Copyright (c) 2026 Magnominus
;
; SPDX-License-Identifier: GPL-2.0-or-later

; The WonderSwan's open boot ROM: 4 KiB at FF000

.equ SIZE	0x1000
.equ SEG	0xff00
	.include "intro/ws.s"
	.include "ws-intro.s"

; The step's four bytes of shades, from CS:SI: eight of them, which the palettes pick from (introPorts)
palette:
	mov dx, 0x1c
.pair:
	cs_lodsb
	out dx, al
	inc dx
	cmp dl, 0x20
	jne .pair
	ret
