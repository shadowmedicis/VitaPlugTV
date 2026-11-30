; VitaPlugTV hardware test - an original u'nSP program for the SPG24x machine profiles.
; No commercial code or data (GPL-3.0-or-later, part of VitaPlugTV).
;
; Exercises what the JAKKS Game-Key Ready games rely on, beyond tests/roms/testcard.s:
;   timer A (4096 Hz / overflow 16 -> 256 IRQ2/s), timer B (32768 Hz / 256 -> 128 IRQ2/s),
;   time base TMB1 64 Hz (IRQ7), SPU beat counter (IRQ4, ~50/s), IMA ADPCM channel with
;   channel FIQ (~4394/s), system DMA, sprite DMA, 24C16 EEPROM bit-banged on GPIO port C,
;   far CALL into segment 1, DS-relative loads, PRNG, 16x16 tiles with per-tile attributes,
;   scrolling, sprite flips / sizes / blending.
; Counters after 60 frames are checked by tests/machine/test_machine.c (see the RAM map below).

.equ FRAMES,   0x00
.equ TA_IRQ,   0x01
.equ TB_IRQ,   0x02
.equ TMB_IRQ,  0x03
.equ FIQ_CNT,  0x04
.equ BEAT_IRQ, 0x05
.equ DMA_SUM,  0x06
.equ RNG_OK,   0x07
.equ SEG_OK,   0x08
.equ DS_OK,    0x09
.equ EE_READ,  0x0a
.equ PCBUF,    0x0b
.equ PCDIR,    0x0c
.equ SCROLL,   0x0d
.equ EE_ACK,   0x0f

.equ TEXTMAP,  0x0800
.equ SPRTAB,   0x1400
.equ GFX8,     0x6000          ; 8x8 font tiles (same layout as the test card)
.equ GFX16,    0xa000          ; 16x16 background tiles
.equ SPRGFX,   0xb000          ; sprites: tile 1 = 16x16 ball, 32x32 ring at tile index 1 of size 32
.equ BGMAP,    0x8000
.equ BGATTR,   0x8200
.equ ADPCM,    0x9000
.equ DMASRC,   0x9200
.equ FONT_FIRST_TILE, 16

.org 0x4000
reset:  int off
        ld sp, #0x27ff
        ld r1, #0
        ld r2, #0
clr:    st r1, [r2++]
        cmp r2, #0x1800
        jne clr

        ; palette: banks 0-3 background ramps, bank 4 text, bank 5 sprites
        ld r2, #0x2b00
        ld r3, #palette
pal:    ld r1, [r3++]
        st r1, [r2++]
        cmp r2, #0x2b60
        jne pal

        ; page 1: 16x16 tiles, 4bpp, per-tile attributes from BGATTR, scrolled in vblank
        ld r1, #0x0051
        st r1, [0x2812]
        ld r1, #0x0008
        st r1, [0x2813]
        ld r1, #BGMAP
        st r1, [0x2814]
        ld r1, #BGATTR
        st r1, [0x2815]
        ld r1, #0x280                 ; GFX16 / 0x40
        st r1, [0x2820]
        ; page 2: text, priority 2, palette bank 4
        ld r1, #0x2401
        st r1, [0x2818]
        ld r1, #0x000a
        st r1, [0x2819]
        ld r1, #TEXTMAP
        st r1, [0x281a]
        ld r1, #0x180
        st r1, [0x2821]
        ld r1, #0x2c0                 ; SPRGFX / 0x40
        st r1, [0x2822]
        ld r1, #3
        st r1, [0x2842]
        ld r1, #1
        st r1, [0x282a]               ; blend level 1 (50 %)

        ; sprite table in RAM, copied by sprite DMA
        ld r2, #SPRTAB
        ld r3, #sprinit
spr:    ld r1, [r3++]
        st r1, [r2++]
        cmp r2, #SPRTAB+16
        jne spr
        ld r1, #SPRTAB
        st r1, [0x2870]
        ld r1, #0
        st r1, [0x2871]
        ld r1, #16
        st r1, [0x2872]               ; sprite DMA: 16 words to sprite RAM

        ; system DMA: 32 words ROM -> RAM 0x0400, then sum them
        ld r1, #DMASRC
        st r1, [0x3e00]
        ld r1, #0
        st r1, [0x3e01]
        ld r1, #0x0400
        st r1, [0x3e03]
        ld r1, #32
        st r1, [0x3e02]
        ld r1, #0
        ld r2, #0x0400
dsum:   add r1, [r2++]
        cmp r2, #0x0420
        jne dsum
        st r1, [DMA_SUM]

        ; PRNG: two reads differ
        ld r1, [0x3d2c]
        ld r2, [0x3d2c]
        cmp r1, r2
        je rng_bad
        ld r1, #1
        st r1, [RNG_OK]
rng_bad:
        ; far call into segment 1
        call seg1_fn
        st r1, [SEG_OK]
        ; DS-relative load: DS = 1, word 0x8100 -> 0x018100
        ld r1, #1
        st r1, [0x3d2f]
        ld r2, #0x8100
        ld r3, ds:[r2]
        st r3, [DS_OK]
        ld r1, #0
        st r1, [0x3d2f]

        ; EEPROM on port C: bit 1 = SCL (output), bit 0 = SDA (open drain through the direction bit)
        ld r1, #0x0003
        st r1, [0x3d0e]               ; attribute: no inversion
        ld r1, #0x0002
        st r1, [PCBUF]
        st r1, [0x3d0c]
        st r1, [PCDIR]
        st r1, [0x3d0d]
        call i2c_start
        ld r1, #0xa0
        call i2c_wbyte
        ld r1, #0x10
        call i2c_wbyte
        ld r1, #0xa5
        call i2c_wbyte
        call i2c_stop
        call i2c_start
        ld r1, #0xa0
        call i2c_wbyte
        ld r1, #0x10
        call i2c_wbyte
        call i2c_start
        ld r1, #0xa1
        call i2c_wbyte
        call i2c_rbyte
        st r1, [EE_READ]
        call i2c_stop

        ; static text
        ld r1, #TEXTMAP+64*1+2
        ld r2, #s_title
        call print

        ; SPU channel 1: IMA ADPCM, hardware loop, channel FIQ; beat counter IRQ4
        ld r1, #ADPCM
        st r1, [0x3010]
        st r1, [0x3012]
        ld r1, #0xa000                ; ADPCM + tone mode 2
        st r1, [0x3011]
        ld r1, #0x4040
        st r1, [0x3013]
        ld r1, #0x007f
        st r1, [0x3015]
        ld r1, #0
        st r1, [0x3210]
        ld r1, #0x2000
        st r1, [0x3214]               ; 4394.5 Hz
        ld r1, #0x7f
        st r1, [0x3401]
        ld r1, #0x0080
        st r1, [0x340d]
        ld r1, #0x0002
        st r1, [0x3402]               ; FIQ enable, channel 1
        st r1, [0x3400]               ; channel 1 on
        ld r1, #70
        st r1, [0x3404]               ; beat base count
        ld r1, #0x8014
        st r1, [0x3405]               ; BIE + 20 beats

        ; timers
        ld r1, #0xfff0
        st r1, [0x3d12]               ; timer A preload
        ld r1, #0x0034
        st r1, [0x3d13]               ; source A 4096 Hz, source B "1"
        ld r1, #0xff00
        st r1, [0x3d16]               ; timer B preload
        ld r1, #2
        st r1, [0x3d17]               ; 32768 Hz
        ld r1, #1
        st r1, [0x3d18]               ; timer B on
        ld r1, #3
        st r1, [0x3d10]               ; time base: TMB1 64 Hz, TMB2 128 Hz
        ld r1, #0x0c01
        st r1, [0x3d21]               ; IRQ enable: timer A, timer B, TMB1
        ld r1, #1
        st r1, [0x2862]               ; vblank IRQ
        int irq,fiq
main:   jmp main

; ------------------------------------------------------------- I2C (port C)
scl_hi: ld r3, [PCBUF]
        or r3, #2
        goto scl_w
scl_lo: ld r3, [PCBUF]
        and r3, #0xfffd
scl_w:  st r3, [PCBUF]
        st r3, [0x3d0c]
        retf
sda_hi: ld r3, [PCDIR]
        and r3, #0xfffe
        goto sda_w
sda_lo: ld r3, [PCDIR]
        or r3, #1
sda_w:  st r3, [PCDIR]
        st r3, [0x3d0d]
        retf
i2c_start:
        call sda_hi
        call scl_hi
        call sda_lo
        call scl_lo
        retf
i2c_stop:
        call sda_lo
        call scl_hi
        call sda_hi
        retf
; r1 = byte; acknowledge bit ORed into EE_ACK
i2c_wbyte:
        ld r2, #8
wb_l:   test r1, #0x80
        je wb_0
        call sda_hi
        jmp wb_c
wb_0:   call sda_lo
wb_c:   call scl_hi
        call scl_lo
        ld r1, r1 lsl 1
        sub r2, #1
        jne wb_l
        call sda_hi
        call scl_hi
        ld r4, [0x3d0b]
        and r4, #1
        ld r3, [EE_ACK]
        or r3, r4
        st r3, [EE_ACK]
        call scl_lo
        retf
; -> r1 = byte read, then NACK
i2c_rbyte:
        ld r1, #0
        ld r2, #8
        call sda_hi
rb_l:   call scl_hi
        ld r1, r1 lsl 1
        ld r4, [0x3d0b]
        and r4, #1
        or r1, r4
        call scl_lo
        sub r2, #1
        jne rb_l
        call sda_hi
        call scl_hi
        call scl_lo
        retf

; ------------------------------------------------------------- helpers
print:  ld r3, [r2++]
        cmp r3, #0xffff
        je print_end
        st r3, [r1++]
        jmp print
print_end:
        retf
hex4:   ld r4, #4
hex_l:  ld r3, r2 lsr 4
        ld r3, r3 lsr 4
        ld r3, r3 lsr 4
        and r3, #0x000f
        add r3, #FONT_FIRST_TILE
        st r3, [r1++]
        ld r2, r2 lsl 4
        sub r4, #1
        jne hex_l
        retf
; r1 = text address, r2 = label string, r3 = RAM variable address
line:   push r3-r3
        call print
        pop r3-r3
        ld r2, [r3]
        call hex4
        retf

; ------------------------------------------------------------ interrupts
irq0:   push r1-bp
        ld r1, #1
        st r1, [0x2863]
        ld r1, [FRAMES]
        add r1, #1
        st r1, [FRAMES]
        ld r1, [SCROLL]
        add r1, #1
        st r1, [SCROLL]
        st r1, [0x2810]
        ld r1, r1 lsr 1
        st r1, [0x2811]
        ld r1, #TEXTMAP+64*4+2
        ld r2, #s_ta
        ld r3, #TA_IRQ
        call line
        ld r1, #TEXTMAP+64*5+2
        ld r2, #s_tb
        ld r3, #TB_IRQ
        call line
        ld r1, #TEXTMAP+64*6+2
        ld r2, #s_tmb
        ld r3, #TMB_IRQ
        call line
        ld r1, #TEXTMAP+64*7+2
        ld r2, #s_beat
        ld r3, #BEAT_IRQ
        call line
        ld r1, #TEXTMAP+64*8+2
        ld r2, #s_fiq
        ld r3, #FIQ_CNT
        call line
        ld r1, #TEXTMAP+64*9+2
        ld r2, #s_dma
        ld r3, #DMA_SUM
        call line
        ld r1, #TEXTMAP+64*10+2
        ld r2, #s_seg
        ld r3, #SEG_OK
        call line
        ld r1, #TEXTMAP+64*11+2
        ld r2, #s_ds
        ld r3, #DS_OK
        call line
        ld r1, #TEXTMAP+64*12+2
        ld r2, #s_ee
        ld r3, #EE_READ
        call line
        ld r1, #TEXTMAP+64*13+2
        ld r2, #s_frame
        ld r3, #FRAMES
        call line
        pop r1-bp
        reti

irq2:   push r1-r2
        ld r1, [0x3d22]               ; IRQ status
        test r1, #0x0800
        je i2_b
        ld r2, [TA_IRQ]
        add r2, #1
        st r2, [TA_IRQ]
        st r2, [0x3d15]               ; timer A IRQ clear
i2_b:   test r1, #0x0400
        je i2_end
        ld r2, [TB_IRQ]
        add r2, #1
        st r2, [TB_IRQ]
        st r2, [0x3d19]               ; timer B IRQ clear
i2_end: pop r1-r2
        reti

irq4:   push r1-r1
        ld r1, #0xc014                ; clear BIS, BIE + 20 beats again
        st r1, [0x3405]
        ld r1, [BEAT_IRQ]
        add r1, #1
        st r1, [BEAT_IRQ]
        pop r1-r1
        reti

irq7:   push r1-r1
        ld r1, #0x0001
        st r1, [0x3d22]               ; clear TMB1
        ld r1, [TMB_IRQ]
        add r1, #1
        st r1, [TMB_IRQ]
        pop r1-r1
        reti

fiq:    push r1-r1
        ld r1, #0x0002
        st r1, [0x3403]               ; acknowledge channel 1
        ld r1, [FIQ_CNT]
        add r1, #1
        st r1, [FIQ_CNT]
        pop r1-r1
        reti

unused_irq:
        reti

; ------------------------------------------------------------------ data
sprinit:
        .dw 1, 40, 150, 0x2551          ; 16x16 4bpp, priority 2, palette bank 5
        .dw 1, 80, 150, 0x255d          ; same, flipped in x and y
        .dw 1, 64, 170, 0x6551          ; same, blended
        .dw 1, 200, 120, 0x25a1         ; 32x32 ring (tile 1 of the 32x32 size)

palette:                                ; banks 0-3: background ramps (grey, red, green, blue)
        .dw 0x0000, 0x0842, 0x1084, 0x18c6, 0x2108, 0x294a, 0x318c, 0x39ce, 0x4210, 0x4a52, 0x5294, 0x5ad6, 0x6318, 0x6b5a, 0x739c, 0x7bde
        .dw 0x7c00, 0x7c21, 0x7c42, 0x7c63, 0x7c84, 0x7ca5, 0x7cc6, 0x7ce7, 0x7d08, 0x7d29, 0x7d4a, 0x7d6b, 0x7d8c, 0x7dad, 0x7dce, 0x7def
        .dw 0x03e0, 0x07e1, 0x0be2, 0x0fe3, 0x13e4, 0x17e5, 0x1be6, 0x1fe7, 0x23e8, 0x27e9, 0x2bea, 0x2feb, 0x33ec, 0x37ed, 0x3bee, 0x3fef
        .dw 0x001f, 0x043f, 0x085f, 0x0c7f, 0x109f, 0x14bf, 0x18df, 0x1cff, 0x211f, 0x253f, 0x295f, 0x2d7f, 0x319f, 0x35bf, 0x39df, 0x3dff
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000    ; bank 4: text
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x7e20, 0x7fff
        .dw 0x8000, 0x7e20, 0x7f08, 0x6140, 0x7fff, 0x8000, 0x8000, 0x8000    ; bank 5: sprites
        .dw 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000

s_title: .str "VITAPLUGTV HARDWARE TEST"
s_ta:    .str "TIMER A IRQ   "
s_tb:    .str "TIMER B IRQ   "
s_tmb:   .str "TMB1 IRQ      "
s_beat:  .str "BEAT IRQ      "
s_fiq:   .str "CHANNEL FIQ   "
s_dma:   .str "SYSTEM DMA    "
s_seg:   .str "FAR CALL      "
s_ds:    .str "DS LOAD       "
s_ee:    .str "EEPROM READ   "
s_frame: .str "FRAMES        "

.org GFX8
        .fill 16*16, 0
        .font8 "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-:./ "

.org BGMAP                              ; 32 x 16 tiles of 16x16
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
        .dw 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2
        .dw 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1
.org BGATTR                             ; one byte per tile: flip (bits 4-5) | palette bank (bits 0-3)
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001
        .dw 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302, 0x0100, 0x1302
        .dw 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001, 0x2203, 0x3001

.org ADPCM
        .rep 32
        .dw 0x7719, 0x9977
        .endr
        .dw 0xffff
.org DMASRC
        .dw 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
        .dw 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32

.org GFX16
        .fill 64, 0
        .pix "6666cccc6666cccc"
        .pix "6222c8886222c888"
        .pix "6222c8886222c888"
        .pix "6222c8886222c888"
        .pix "cccc6666cccc6666"
        .pix "c8886222c8886222"
        .pix "c8886222c8886222"
        .pix "c8886222c8886222"
        .pix "6666cccc6666cccc"
        .pix "6222c8886222c888"
        .pix "6222c8886222c888"
        .pix "6222c8886222c888"
        .pix "cccc6666cccc6666"
        .pix "c8886222c8886222"
        .pix "c8886222c8886222"
        .pix "c8886222c8886222"
        .pix "1122334455667788"
        .pix "1223344556677889"
        .pix "2233445566778899"
        .pix "233445566778899a"
        .pix "33445566778899aa"
        .pix "3445566778899aab"
        .pix "445566778899aabb"
        .pix "45566778899aabbc"
        .pix "5566778899aabbcc"
        .pix "566778899aabbccd"
        .pix "66778899aabbccdd"
        .pix "6778899aabbccdde"
        .pix "778899aabbccddee"
        .pix "78899aabbccddeef"
        .pix "8899aabbccddeeff"
        .pix "899aabbccddeeff1"
        .pix "ffffffffffffffff"
        .pix "f33888888888833f"
        .pix "f33388888888333f"
        .pix "f83338888883338f"
        .pix "f88333888833388f"
        .pix "f88833388333888f"
        .pix "f88883333338888f"
        .pix "f88888333388888f"
        .pix "f88888333388888f"
        .pix "f88883333338888f"
        .pix "f88833388333888f"
        .pix "f88333888833388f"
        .pix "f83338888883338f"
        .pix "f33388888888333f"
        .pix "f33888888888833f"
        .pix "ffffffffffffffff"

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
        .fill 128, 0
        .pix "00000000000000000000000000000000"
        .pix "00000000000333331111100000000000"
        .pix "00000000333333331111111100000000"
        .pix "00000003333311111111111110000000"
        .pix "00000033331112222221111111000000"
        .pix "00000333112222222222221111100000"
        .pix "00003331122222222222222111110000"
        .pix "00033311222222222222222211111000"
        .pix "00333112222220000002222221111100"
        .pix "00333122222000000000022222111100"
        .pix "00331222220000000000002222211100"
        .pix "03331222200000000000000222211110"
        .pix "03311222200000000000000222211110"
        .pix "03312222000000000000000022221110"
        .pix "03312222000000000000000022221110"
        .pix "03312222000000000000000022221110"
        .pix "03312222000000000000000022221110"
        .pix "03312222000000000000000022221110"
        .pix "03312222000000000000000022221110"
        .pix "03311222200000000000000222211110"
        .pix "03331222200000000000000222211110"
        .pix "00331222220000000000002222211100"
        .pix "00333122222000000000022222111100"
        .pix "00333112222220000002222221111100"
        .pix "00033311222222222222222211111000"
        .pix "00003331122222222222222111110000"
        .pix "00000333112222222222221111100000"
        .pix "00000033331112222221111111000000"
        .pix "00000003333311111111111110000000"
        .pix "00000000333333331111111100000000"
        .pix "00000000000333331111100000000000"
        .pix "00000000000000000000000000000000"

; ---------------------------------------------------------------- vectors
.org 0xfff5
        .dw unused_irq, fiq, reset, irq0, unused_irq, irq2, unused_irq, irq4, unused_irq, unused_irq, irq7

; ------------------------------------------------------- segment 1 (far)
.org 0x18000
seg1_fn:
        ld r1, #0x5e61
        retf
.org 0x18100
        .dw 0xd5d5
