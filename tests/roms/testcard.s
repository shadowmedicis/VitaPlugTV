; VitaPlugTV test card - an original u'nSP program for the SPG24x machine profiles.
; It contains no commercial code or data (GPL-3.0-or-later, part of VitaPlugTV).
;
; What it exercises: CPU self test (ALU, shifts, MUL, CALL/RETF, PUSH/POP, branches),
; vblank IRQ0, 1024 Hz IRQ6, two tile pages (8x8 4bpp), one 16x16 sprite, palette RAM,
; input port A (JAKKS GKR P1 layout) and an SPU channel playing a looped 8-bit square wave
; while button A is held.
;
; Results the test bench checks (RAM, see tests/machine/test_testcard.c):
;   [0x0008] = 0x600D when the boot self test passed, 0xBADn otherwise
;   [0x0000] = vblank IRQ count, [0x0001] = 1024 Hz IRQ count, [0x0002] = last port A value
; Build: python3 tools/unsp_asm/unsp_asm.py tests/roms/testcard.s testcard.bin

.equ FRAMES,   0x0000
.equ TICKS,    0x0001
.equ INPUT,    0x0002
.equ SPR_X,    0x0003
.equ SPR_Y,    0x0004
.equ DX,       0x0005
.equ DY,       0x0006
.equ SOUND_ON, 0x0007
.equ SELFTEST, 0x0008
.equ SCRATCH,  0x0009

.equ TEXTMAP,  0x0800          ; page 2 tilemap in RAM (64 x 32 entries)
.equ GFX,      0x6000          ; 8x8 tiles (segment register = GFX / 0x40)
.equ SPRGFX,   0x7000          ; 16x16 sprite tiles
.equ BARMAP,   0x8000          ; page 1 tilemap in ROM
.equ WAVE,     0x9000          ; 8-bit PCM square wave
.equ FONT_FIRST_TILE, 16

; ---------------------------------------------------------------- reset
.org 0x4000
reset:
        int off
        ld sp, #0x27ff
        ; clear work RAM 0x0000-0x0fff (variables + page 2 tilemap)
        ld r1, #0
        ld r2, #0
clr:    st r1, [r2++]
        cmp r2, #0x1000
        jne clr

        call selftest

        ; palette RAM (0x2b00): bank 0 = bars, bank 1 = text, bank 2 = sprite
        ld r2, #0x2b00
        ld r3, #palette
pal:    ld r1, [r3++]
        st r1, [r2++]
        cmp r2, #0x2b30
        jne pal

        ; page 1: bars from ROM, 8x8 tiles, 4bpp, priority 0, palette bank 0, no per-tile attributes
        ld r1, #0x0001
        st r1, [0x2812]
        ld r1, #0x000a
        st r1, [0x2813]
        ld r1, #BARMAP
        st r1, [0x2814]
        ld r1, #0
        st r1, [0x2810]
        st r1, [0x2811]
        ; page 2: text, priority 1, palette bank 1
        ld r1, #0x1101
        st r1, [0x2818]
        ld r1, #0x000a
        st r1, [0x2819]
        ld r1, #TEXTMAP
        st r1, [0x281a]
        ld r1, #0
        st r1, [0x2816]
        st r1, [0x2817]
        ; graphics segments
        ld r1, #0x180                 ; GFX / 0x40
        st r1, [0x2820]
        st r1, [0x2821]
        ld r1, #0x1c0                 ; SPRGFX / 0x40
        st r1, [0x2822]
        ld r1, #3                     ; sprites on, top-left coordinates
        st r1, [0x2842]

        ; static text
        ld r1, #TEXTMAP+64*1+10
        ld r2, #s_title
        call print
        ld r1, #TEXTMAP+64*24+6
        ld r2, #s_frame
        call print
        ld r1, #TEXTMAP+64*26+6
        ld r2, #s_input
        call print
        ld r1, #TEXTMAP+64*28+6
        ld r2, #s_selftest
        call print
        ld r1, #TEXTMAP+64*28+17
        ld r2, #s_ok
        ld r3, [SELFTEST]
        cmp r3, #0x600d
        je st_ok
        ld r2, #s_fail
st_ok:  call print

        ; sprite start
        ld r1, #40
        st r1, [SPR_X]
        ld r1, #100
        st r1, [SPR_Y]
        ld r1, #2
        st r1, [DX]
        st r1, [DY]

        ; SPU channel 0: 8-bit PCM, hardware loop, centre pan, full volume, ~440 Hz square
        ld r1, #WAVE
        st r1, [0x3000]               ; wave address
        st r1, [0x3002]               ; loop address
        ld r1, #0x2000
        st r1, [0x3001]               ; mode: tone mode 2 (HW loop), 8-bit
        ld r1, #0x407f
        st r1, [0x3003]               ; pan 0x40 / volume 0x7f
        ld r1, #0x007f
        st r1, [0x3005]               ; envelope data: EDD 0x7f
        ld r1, #0
        st r1, [0x3200]               ; phase high
        ld r1, #0x6687
        st r1, [0x3204]               ; phase: 14080 Hz sample rate = 440 Hz with 32 samples
        ld r1, #0x7f
        st r1, [0x3401]               ; main volume
        ld r1, #0x0080
        st r1, [0x340d]               ; control: volume select x1

        ; interrupts: vblank (video IRQ0) and 1024 Hz (IRQ6)
        ld r1, #1
        st r1, [0x2862]
        ld r1, #0x0010
        st r1, [0x3d21]
        int irq

main:   jmp main

; ------------------------------------------------------------- self test
selftest:
        ld r1, #0x1234
        add r1, #0x4321
        cmp r1, #0x5555
        jne bad1
        ld r1, #0xffff                ; carry out and zero
        add r1, #1
        jne bad2
        jnc bad2_n
        goto st_c
bad2_n: goto bad2
st_c:   ld r1, #0x00f0
        ld r2, r1 lsl 4
        cmp r2, #0x0f00
        jne bad3
        ld r1, #0x0100
        ld r2, #0x0010
        mul r1, r2
        cmp r3, #0x1000
        jne bad4
        ld r1, #0xaaaa
        ld r2, #0x5555
        push r1-r2
        ld r1, #0
        ld r2, #0
        pop r1-r2
        cmp r1, #0xaaaa
        jne bad5
        cmp r2, #0x5555
        jne bad5
        ld r1, #5
        call double_it
        cmp r1, #10
        jne bad6
        ld r1, #0xfffe                ; signed compare: -2 < 3
        cmp r1, #3
        jge bad7
        ld r1, #0x600d
        st r1, [SELFTEST]
        retf
bad1:   ld r1, #0xbad1
        goto bad
bad2:   ld r1, #0xbad2
        goto bad
bad3:   ld r1, #0xbad3
        goto bad
bad4:   ld r1, #0xbad4
        goto bad
bad5:   ld r1, #0xbad5
        goto bad
bad6:   ld r1, #0xbad6
        goto bad
bad7:   ld r1, #0xbad7
bad:    st r1, [SELFTEST]
        retf

double_it:
        add r1, r1
        retf

; ------------------------------------------------- print / hex helpers
; print: r1 = tilemap address, r2 = string (tile indexes, 0xffff ends)
print:  ld r3, [r2++]
        cmp r3, #0xffff
        je print_end
        st r3, [r1++]
        jmp print
print_end:
        retf

; hex4: r1 = tilemap address, r2 = value (4 digits)
hex4:   ld r4, #4
hex_l:  ld r3, r2 lsr 4
        ld r3, r3 lsr 4
        ld r3, r3 lsr 4
        and r3, #0x000f               ; top nibble (r2 >> 12)
        add r3, #FONT_FIRST_TILE
        st r3, [r1++]
        ld r2, r2 lsl 4
        sub r4, #1
        jne hex_l
        retf

; ------------------------------------------------------------ vblank IRQ
irq0:   push r1-bp
        ld r1, #1
        st r1, [0x2863]               ; acknowledge vblank
        ld r1, [FRAMES]
        add r1, #1
        st r1, [FRAMES]

        ld r1, [0x3d01]               ; port A = P1 (joypad, buttons)
        st r1, [INPUT]

        ; direction from the joypad
        test r1, #0x2000              ; left
        je n_left
        ld r2, #0xfffe
        st r2, [DX]
n_left: test r1, #0x1000              ; right
        je n_right
        ld r2, #2
        st r2, [DX]
n_right:
        test r1, #0x8000              ; up
        je n_up
        ld r2, #0xfffe
        st r2, [DY]
n_up:   test r1, #0x4000              ; down
        je n_down
        ld r2, #2
        st r2, [DY]
n_down:
        ; move and bounce in 0..304 x 0..224
        ld r2, [SPR_X]
        add r2, [DX]
        cmp r2, #0
        jg x_low_ok
        ld r2, #0
        ld r3, #2
        st r3, [DX]
x_low_ok:
        cmp r2, #304
        jl x_hi_ok
        ld r2, #304
        ld r3, #0xfffe
        st r3, [DX]
x_hi_ok:
        st r2, [SPR_X]
        ld r2, [SPR_Y]
        add r2, [DY]
        cmp r2, #16
        jg y_low_ok
        ld r2, #16
        ld r3, #2
        st r3, [DY]
y_low_ok:
        cmp r2, #176
        jl y_hi_ok
        ld r2, #176
        ld r3, #0xfffe
        st r3, [DY]
y_hi_ok:
        st r2, [SPR_Y]

        ; sprite 0: tile 1, x, y, attr (16x16, 4bpp, priority 2, palette bank 2)
        ld r1, #1
        st r1, [0x2c00]
        ld r1, [SPR_X]
        st r1, [0x2c01]
        ld r1, [SPR_Y]
        st r1, [0x2c02]
        ld r1, #0x2251
        st r1, [0x2c03]

        ; counters on screen
        ld r1, #TEXTMAP+64*24+12
        ld r2, [FRAMES]
        call hex4
        ld r1, #TEXTMAP+64*24+24
        ld r2, [TICKS]
        call hex4
        call show_input

        ; sound while button A (P1 0x0800) is held
        ld r1, [INPUT]
        ld r2, #0
        test r1, #0x0800
        je snd
        ld r2, #1
snd:    ld r3, [SOUND_ON]
        cmp r2, r3
        je snd_same
        st r2, [SOUND_ON]
        st r2, [0x3400]               ; channel enable bit 0
snd_same:
        pop r1-bp
        reti

; show_input: letters U D L R A B C D M bright when pressed, '-' otherwise
show_input:
        ld r1, #TEXTMAP+64*26+13
        ld r2, #inmap
si_l:   ld r3, [r2++]                 ; mask
        cmp r3, #0
        je si_end
        ld r4, [r2++]                 ; tile when pressed
        ld bp, [INPUT]
        and bp, r3
        jne si_on
        ld r4, #FONT_FIRST_TILE+36    ; '-'
si_on:  st r4, [r1++]
        ld r4, #0
        st r4, [r1++]
        jmp si_l
si_end: retf

; ---------------------------------------------------------- 1024 Hz IRQ6
irq6:   push r1-r1
        ld r1, #0x0010
        st r1, [0x3d22]               ; clear the 1024 Hz status bit
        ld r1, [TICKS]
        add r1, #1
        st r1, [TICKS]
        pop r1-r1
        reti

unused_irq:
        reti

; ------------------------------------------------------------------ data
palette:
        ; bank 0 (bars): black white yellow cyan green magenta red blue navy orange gray dkgray elecblue
        .dw 0x0000, 0x7fff, 0x7fe0, 0x03ff, 0x03e0, 0x7c1f, 0x7c00, 0x001f
        .dw 0x0446, 0x7e20, 0x4210, 0x2108, 0x15bf, 0x0000, 0x0000, 0x0000
        ; bank 1 (text): 0 transparent, 15 white
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x7e20, 0x7fff
        ; bank 2 (sprite): 0 transparent, 1 orange, 2 light orange, 3 dark orange
        .dw 0x8000, 0x7e20, 0x7f08, 0x6140, 0x7fff, 0x8000, 0x8000, 0x8000
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000

inmap:  .dw 0x8000, FONT_FIRST_TILE+30   ; U
        .dw 0x4000, FONT_FIRST_TILE+13   ; D
        .dw 0x2000, FONT_FIRST_TILE+21   ; L
        .dw 0x1000, FONT_FIRST_TILE+27   ; R
        .dw 0x0800, FONT_FIRST_TILE+10   ; A
        .dw 0x0400, FONT_FIRST_TILE+11   ; B
        .dw 0x0200, FONT_FIRST_TILE+12   ; C
        .dw 0x0100, FONT_FIRST_TILE+13   ; D
        .dw 0x0020, FONT_FIRST_TILE+22   ; M
        .dw 0

; ---------------------------------------------------------------- tiles
.org GFX
        .fill 16, 0                    ; tile 0 (never drawn)
tile1:                                 ; tiles 1..8: solid colours 1..8
        .rep 8
        .pix "11111111"
        .endr
        .rep 8
        .pix "22222222"
        .endr
        .rep 8
        .pix "33333333"
        .endr
        .rep 8
        .pix "44444444"
        .endr
        .rep 8
        .pix "55555555"
        .endr
        .rep 8
        .pix "66666666"
        .endr
        .rep 8
        .pix "77777777"
        .endr
        .rep 8
        .pix "88888888"
        .endr
        .rep 8                         ; tile 9: black (colour 0)
        .pix "00000000"
        .endr
        .rep 8                         ; tile 10: orange
        .pix "99999999"
        .endr
        .rep 8                         ; tile 11: gray
        .pix "AAAAAAAA"
        .endr
        .rep 8                         ; tile 12: dark gray
        .pix "BBBBBBBB"
        .endr
        .rep 8                         ; tile 13: electric blue
        .pix "CCCCCCCC"
        .endr
        .fill 16*2, 0                  ; tiles 14, 15 unused
; tiles 16..: font (index = position in this string)
        .font8 "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-:./ "

; 16x16 sprite, tile 1 (tile 0 = 64 words)
.org SPRGFX
        .fill 64, 0
        .pix "0000033333300000"
        .pix "0003311111133000"
        .pix "0031122222111300"
        .pix "0311222442211130"
        .pix "0312224444221130"
        .pix "3112224444221113"
        .pix "3112222442221113"
        .pix "3111222222211113"
        .pix "3111122222111113"
        .pix "3111111111111113"
        .pix "3111111111111113"
        .pix "0311111111111130"
        .pix "0311111111111130"
        .pix "0031111111111300"
        .pix "0003311111133000"
        .pix "0000033333300000"

; ------------------------------------------------- page 1 tilemap (ROM)
; 64 entries per row (512 px), 32 rows (256 lines); 40 x 30 visible
.org BARMAP
        .rep 3                         ; rows 0-2: navy
        .fill 64, 8
        .endr
        .rep 15                        ; rows 3-17: colour bars
        .fill 5, 1
        .fill 5, 2
        .fill 5, 3
        .fill 5, 4
        .fill 5, 5
        .fill 5, 6
        .fill 5, 7
        .fill 5, 9
        .fill 24, 0
        .endr
        .rep 3                         ; rows 18-20: gray steps
        .fill 5, 9
        .fill 5, 12
        .fill 5, 11
        .fill 5, 1
        .fill 5, 13
        .fill 5, 10
        .fill 5, 12
        .fill 5, 9
        .fill 24, 0
        .endr
        .fill 64, 8                    ; row 21
        .fill 64, 10                   ; row 22: orange stripe
        .rep 9                         ; rows 23-31: navy
        .fill 64, 8
        .endr

; ---------------------------------------------------------- PCM square
.org WAVE
        .fill 8, 0xc0c0                ; 16 samples high
        .fill 8, 0x4040                ; 16 samples low
        .dw 0xffff                     ; end marker: loop

; ---------------------------------------------------------------- strings
s_title:    .str "VITAPLUGTV TEST CARD"
s_frame:    .str "FRAME       TICKS"
s_input:    .str "INPUT:"
s_selftest: .str "SELFTEST:"
s_ok:       .str "OK"
s_fail:     .str "FAIL"

; ---------------------------------------------------------------- vectors
; 0xfff6 FIQ, 0xfff7 reset, 0xfff8..0xffff IRQ0..7 (unsp.cpp: vectorbase 0xfff0)
.org 0xfff5
        .dw unused_irq                 ; break
        .dw unused_irq                 ; FIQ
        .dw reset
        .dw irq0                       ; IRQ0: video
        .dw unused_irq                 ; IRQ1
        .dw unused_irq                 ; IRQ2: timers
        .dw unused_irq                 ; IRQ3: UART/ADC
        .dw unused_irq                 ; IRQ4: SPU beat
        .dw unused_irq                 ; IRQ5: external
        .dw irq6                       ; IRQ6: 1024/2048/4096 Hz
        .dw unused_irq                 ; IRQ7: TMB / 4 Hz / key
