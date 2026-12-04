; VitaPlugTV SPG110 test - an original u'nSP program for the SunPlus SPG110 machine ("soc=110").
; It contains no commercial code or data (GPL-3.0-or-later, part of VitaPlugTV).
;
; What it exercises (MAME spg110.cpp / spg110_video.cpp behaviour):
;   video DMA from ROM to the video memory (palette fill, tile map fills, busy flag + DMA timer),
;   the manual DMA data port (sprite tables), HSL palette, two 8x8 4bpp tile pages with priorities
;   and a transparent colour (P_Trptcolor), one 16x16 sprite, vblank IRQ0 and the raster IRQ
;   (line 120: the lower half scrolls the other way, drawn by a partial update), the 1024 Hz timer
;   on its SPG110 line (IRQ5) and an SPU channel using the SPG110 phase register (0x300e).
;
; Results checked by tests/machine/test_spg110.c (RAM):
;   [0x0000] vblank count, [0x0001] raster IRQ count, [0x0002] 1024 Hz ticks, [0x0003] = 0x600D
;   when every DMA finished (busy flag seen clear), [0x0004] sprite x
; Build: python3 tools/unsp_asm/unsp_asm.py tests/roms/spg110test.s spg110test.bin 0x20000

.equ FRAMES,   0x0000
.equ RASTERS,  0x0001
.equ TICKS,    0x0002
.equ DMAOK,    0x0003
.equ SPR_X,    0x0004

.equ GFX,      0x6000          ; tiles: bitmap base = segment 0x180 * 0x40; 16 words per 8x8 4bpp tile
.equ PALDATA,  0x8000
.equ WAVE,     0x9000

; ---------------------------------------------------------------- reset
.org 0x4000
reset:
        int off
        ld sp, #0x0fff                ; SPG110 work RAM is 0x0000-0x0fff
        ld r1, #0
        ld r2, #0
clr:    st r1, [r2++]
        cmp r2, #0x0f00
        jne clr
        ld r1, #0x600d
        st r1, [DMAOK]

        ; palette: 48 HSL entries from ROM (DMA to video address 0x4000)
        ld r1, #PALDATA
        ld r2, #0x4000
        ld r3, #1
        ld r4, #48
        call dma
        ; page 0 tile map (video 0x0000-0x07ff): tile 1 everywhere, then a band of tile 2
        ld r1, #tile1
        ld r2, #0x0000
        ld r3, #0                     ; source step 0: fill
        ld r4, #0x0800
        call dma
        ld r1, #tile2
        ld r2, #0x0000+64*12
        ld r3, #0
        ld r4, #64*4
        call dma
        ; page 1 tile map (video 0x0800-0x0fff): tile 3 on rows 4-7 and 20-23, empty elsewhere
        ld r1, #tile3
        ld r2, #0x0800+64*4
        ld r3, #0
        ld r4, #64*4
        call dma
        ld r1, #tile3
        ld r2, #0x0800+64*20
        ld r3, #0
        ld r4, #64*4
        call dma

        ; colour 0 of palette bank 1 is transparent (P_Trptcolor1 = 0x10 | 0)
        ld r1, #0x0010
        st r1, [0x2051]
        ; tile base for both pages and the sprites
        ld r1, #0x180
        st r1, [0x2020]
        ; page 0: 4bpp 8x8, palette 0, priority 0, enabled, attributes from the register (regset)
        ld r1, #0x0001
        st r1, [0x2012]
        ld r1, #0x000a
        st r1, [0x2013]
        ld r1, #0x0000
        st r1, [0x2014]
        ; page 1: 4bpp 8x8, palette 1, priority 1
        ld r1, #0x1101
        st r1, [0x2018]
        ld r1, #0x000a
        st r1, [0x2019]
        ld r1, #0x0800
        st r1, [0x201a]
        ld r1, #96
        st r1, [SPR_X]

        ; SPU channel 0 (SPG110: registers 0x3000-0x307f, phase at 0x300e, 16-bit samples)
        ld r1, #WAVE
        st r1, [0x3000]               ; wave address
        st r1, [0x3002]               ; loop address
        ld r1, #0x2000
        st r1, [0x3001]               ; tone mode 2: hardware loop
        ld r1, #0x407f
        st r1, [0x3003]               ; pan 0x40, volume 0x7f
        ld r1, #0x007f
        st r1, [0x3005]               ; envelope data
        ld r1, #0x6687
        st r1, [0x300e]               ; phase: 14080 Hz
        ld r1, #0x7f
        st r1, [0x3101]               ; main volume
        ld r1, #0x0080
        st r1, [0x310d]               ; control: volume select
        ld r1, #1
        st r1, [0x3100]               ; channel 0 on

        ; raster IRQ at line 120, vblank + raster enabled; 1024 Hz timer (I/O at 0x3200)
        ld r1, #120
        st r1, [0x2036]
        ld r1, #0
        st r1, [0x2037]
        ld r1, #0x0014
        st r1, [0x2063]
        ld r1, #0x0010
        st r1, [0x3221]
        int irq
main:   jmp main

; dma: r1 = source (ROM, segment 0), r2 = video address, r3 = source step, r4 = length
dma:    st r1, [0x2066]
        ld r1, #0
        st r1, [0x2067]
        st r2, [0x2060]
        st r3, [0x2068]
        ld r1, #1
        st r1, [0x2064]               ; destination step
        st r4, [0x2062]               ; start
        ld r1, [0x2063]
        test r1, #0x0800              ; busy right after the start
        jne dma_w
        ld r1, #0xbad1
        st r1, [DMAOK]
dma_w:  ld r1, [0x2063]
        test r1, #0x0800
        jne dma_w                     ; until the DMA timer ends it
        retf

; ------------------------------------------------- vblank / raster IRQ0
irq0:   push r1-bp
        ld r1, [0x2063]
        test r1, #0x0020
        je not_raster
        ld r2, [RASTERS]
        add r2, #1
        st r2, [RASTERS]
        ld r2, #0
        sub r2, [FRAMES]              ; lower half scrolls the other way
        and r2, #0x01ff
        st r2, [0x2010]
        ld r2, #0x0034                ; acknowledge raster, keep vblank + raster enabled
        st r2, [0x2063]
not_raster:
        ld r1, [0x2063]
        test r1, #0x0008
        je irq0_end
        ld r2, #0x001c                ; acknowledge vblank
        st r2, [0x2063]
        ld r2, [FRAMES]
        add r2, #1
        st r2, [FRAMES]
        and r2, #0x01ff
        st r2, [0x2010]               ; upper half: page 0 x scroll = frame count
        ld r2, [FRAMES]
        and r2, #0x00ff
        st r2, [0x2017]               ; page 1 y scroll
        ; sprite 0 through the manual DMA port: tile 0x10, x, y, attributes
        ld r2, [SPR_X]
        add r2, #1
        and r2, #0x00ff
        st r2, [SPR_X]
        ld r3, #0x2000
        st r3, [0x2060]
        ld r3, #0x0010
        st r3, [0x2065]               ; tile
        ld r3, #0x2100
        st r3, [0x2060]
        ld r3, r2 lsl 4
        ld r3, r3 lsl 4
        or r3, #0x00a0                ; y low byte
        st r3, [0x2065]               ; x << 8 | y
        ld r3, #0x2200
        st r3, [0x2060]
        ld r3, #0xe251                ; x/y high clear, priority 2, palette 2, 16x16, 4bpp
        st r3, [0x2065]
irq0_end:
        pop r1-bp
        reti

; ------------------------------------------------------- 1024 Hz IRQ5
irq5:   push r1-r2
        ld r1, #0x0010
        st r1, [0x3222]               ; acknowledge
        ld r2, [TICKS]
        add r2, #1
        st r2, [TICKS]
        pop r1-r2
        reti

unused_irq:
        reti

; ------------------------------------------------------- data in ROM
tile1:  .dw 1
tile2:  .dw 2
tile3:  .dw 3

.org GFX
        .fill 16, 0                    ; tile 0 (never drawn)
        .rep 2                         ; tile 1: 4x4 checker of colours 1 and 2
        .dw 0x1111, 0x2222
        .dw 0x1111, 0x2222
        .dw 0x2222, 0x1111
        .dw 0x2222, 0x1111
        .endr
        .fill 16, 0x3333               ; tile 2: colour 3
        .rep 2                         ; tile 3: colour 4 frame, transparent centre (palette 1)
        .dw 0x4444, 0x4444
        .dw 0x4000, 0x0004
        .dw 0x4000, 0x0004
        .dw 0x4444, 0x4444
        .endr
.org GFX+64*0x10                       ; 16x16 4bpp sprite tiles are 64 words
        .rep 8                         ; tile 0x10: 16x16 sprite, colour 5 with a colour 6 stripe
        .fill 4, 0x5555
        .fill 4, 0x6666
        .endr

.org PALDATA
        ; HSL words: lum << 10 | sat << 7 | hue
        ; bank 0: 1 blue, 2 dark grey, 3 orange; bank 1: 4 green; bank 2: 5 pink, 6 light grey
        .dw 0x0000, 0xa3ac, 0x3c3c, 0xa380, 0x0000, 0x0000, 0x0000, 0x0000
        .fill 8, 0
        .dw 0x0000, 0x0000, 0x0000, 0x0000, 0xa38b, 0x0000, 0x0000, 0x0000
        .fill 8, 0
        .dw 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xa3c2, 0xe02f, 0x0000
        .fill 8, 0

.org WAVE
        .fill 16, 0xc000               ; 16 high samples
        .fill 16, 0x4000               ; 16 low samples
        .dw 0xffff                     ; end marker: loop

; ---------------------------------------------------------------- vectors
.org 0xfff5
        .dw unused_irq                 ; break
        .dw unused_irq                 ; FIQ (SPG110: sound)
        .dw reset
        .dw irq0                       ; IRQ0: video
        .dw unused_irq                 ; IRQ1
        .dw unused_irq                 ; IRQ2
        .dw unused_irq                 ; IRQ3: timers A/B
        .dw unused_irq                 ; IRQ4: UART/ADC, external
        .dw irq5                       ; IRQ5: 1024/2048/4096 Hz
        .dw unused_irq                 ; IRQ6: TMB / 4 Hz / key
        .dw unused_irq                 ; IRQ7
