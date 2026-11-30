// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC peripheral emulation (Video registers, IRQs,
    sprite DMA, screen updates).
    Port of MAME src/devices/machine/spg2xx_video.cpp (spg24x_video_device).
    The pixel work lives in spg_renderer.c.

*****************************************************************************/
#include "../machine/spg2xx/spg2xx.h"

#include <stdlib.h>
#include <string.h>

#define V                 (m->st.video)
#define VIDEO_IRQ_ENABLE  V.regs[0x62]
#define VIDEO_IRQ_STATUS  V.regs[0x63]

void spg_renderer_reset(Spg2xx *m);
void spg_renderer_update_vcmp(Spg2xx *m);
void spg_renderer_draw_line(Spg2xx *m, int scanline);
void spg_renderer_draw_range(Spg2xx *m, int from, int to);

static void check_video_irq(Spg2xx *m)
{
	const int state = (VIDEO_IRQ_STATUS & VIDEO_IRQ_ENABLE) != 0;
	/* spg2xx_device::videoirq_w */
	if (m->st.fiq_vector == 0)
		spg_irq(m, UNSP_FIQ_LINE, state);
	else
		spg_irq(m, UNSP_IRQ0_LINE, state);
}

void spg_video_reset(Spg2xx *m)
{
	memset(V.regs, 0, sizeof(V.regs));
	V.regs[0x36] = 0xffff;
	V.regs[0x37] = 0xffff;
	spg_timer_stop(m, SPG_EV_SCREENPOS);
	spg_renderer_reset(m);
}

/* screen_device::time_until_pos(vpos, hpos) for a 320x262 screen */
static void arm_screenpos(Spg2xx *m)
{
	const uint64_t frame_q = SPG_Q16(SPG_FRAME_CYCLES);
	const uint64_t now = spg_time(m);
	uint64_t target = m->st.frame_start + (frame_q * V.regs[0x36]) / SPG_LINES
		+ (frame_q * (uint64_t)(V.regs[0x37] << 1)) / ((uint64_t)SPG_LINES * SPG_SCREEN_W);
	while (target <= now)
		target += frame_q;
	spg_timer_start(m, SPG_EV_SCREENPOS, target - now, 0);
}

void spg_video_render_upto(Spg2xx *m, int line)
{
	if (line >= SPG_SCREEN_H)
		line = SPG_SCREEN_H - 1;
	if (!m->render_disabled && (int)m->st.next_line <= line) {
		if (m->rq) {
			SpgRenderQueue *q = m->rq;
			if (q->count < SPG_RQ_MAX) {
				SpgRenderJob *j = &q->job[q->count++];
				j->xram = NULL;
				if (m->xram) {
					const size_t words = 0x400000 - m->xram_base;
					if (!q->xram_cur || q->xram_cur->gen != m->xram_gen) {
						SpgXramSnap *sn = (SpgXramSnap *)malloc(sizeof(SpgXramSnap) + words * 2);
						if (sn) {
							sn->refs = 1;   /* the queue's "current" reference */
							sn->gen = m->xram_gen;
							memcpy(sn->data, m->xram, words * 2);
						}
						spg_xram_release(q->xram_cur);
						q->xram_cur = sn;
					}
					j->xram = q->xram_cur;
					if (j->xram)
						j->xram->refs++;
				}
				j->from = (int)m->st.next_line;
				j->to = line;
				j->sprite_limit = m->st.sprite_limit;
				memcpy(j->ram, m->st.ram, sizeof(j->ram));
				j->video = m->st.video;
				memcpy(j->io_regs, m->st.io.regs, sizeof(j->io_regs));
			} else {
				q->overflow++;
			}
		} else {
			spg_renderer_draw_range(m, (int)m->st.next_line, line);
		}
	}
	if (line + 1 > (int)m->st.next_line)
		m->st.next_line = (uint32_t)(line + 1);
}

static void do_sprite_dma(Spg2xx *m, uint32_t len)
{
	const uint32_t src = V.regs[0x70] & 0x3fff;
	const uint32_t dst = V.regs[0x71];
	for (uint32_t j = 0; j < len; j++) {
		const uint32_t dest = dst + j;
		const uint16_t w = spg2xx_read(m, src + j);
		if (dest < 0x400)
			m->st.ram[0x2c00 + dest] = w;
	}
	V.regs[0x72] = 0;
	if (VIDEO_IRQ_ENABLE & 4) {
		const uint16_t old = VIDEO_IRQ_STATUS;
		VIDEO_IRQ_STATUS |= 4;
		const uint16_t changed = old ^ (VIDEO_IRQ_ENABLE & VIDEO_IRQ_STATUS);
		if (changed)
			check_video_irq(m);
	}
}

uint16_t spg_video_r(Spg2xx *m, uint32_t offset)
{
	switch (offset) {
	case 0x1c: return V.r1c;
	case 0x1d: return V.r1d;
	case 0x1e: return V.r1e;
	case 0x2a: return V.r2a;
	case 0x30: return V.r30;
	case 0x38: return (uint16_t)spg_vpos(m);   /* Current Line */
	case 0x3c: return V.r3c;
	case 0x3e: return 0;                       /* light pen Y (guny_in: no gun on GKR) */
	case 0x3f: return 0;                       /* light pen X */
	case 0x42: return V.r42;
	default: return V.regs[offset];
	}
}

void spg_video_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	switch (offset) {
	case 0x10: case 0x16: V.regs[offset] = data & 0x01ff; break;   /* X scroll */
	case 0x11: case 0x17: V.regs[offset] = data & 0x00ff; break;   /* Y scroll */
	case 0x1c: V.regs[offset] = data; V.r1c = data; spg_renderer_update_vcmp(m); break;
	case 0x1d: V.regs[offset] = data; V.r1d = data; spg_renderer_update_vcmp(m); break;
	case 0x1e: V.regs[offset] = data; V.r1e = data; spg_renderer_update_vcmp(m); break;
	case 0x2a: V.regs[offset] = data & 0x0003; V.r2a = data; break;  /* Blend Level */
	case 0x30:                                                       /* Fade */
		V.regs[offset] = data & 0x00ff;
		if (V.r30 != data) V.lut_dirty = 1;
		V.r30 = data;
		break;
	case 0x36: case 0x37:                                            /* IRQ pos V / H */
		V.regs[offset] = data & 0x01ff;
		if (V.regs[0x37] < 160 && V.regs[0x36] <= 240)
			arm_screenpos(m);
		else
			spg_timer_stop(m, SPG_EV_SCREENPOS);
		break;
	case 0x39: V.regs[offset] = data & 0x0001; break;
	case 0x3c:                                                       /* TV Control 1 */
		V.regs[offset] = data;
		if (V.r3c != data) V.lut_dirty = 1;
		V.r3c = data;
		break;
	case 0x3d: V.regs[offset] = data & 0x000f; break;
	case 0x3e: case 0x3f: break;                                     /* light pen: read only */
	case 0x42: V.regs[offset] = data; V.r42 = data; break;           /* Sprite Control */
	case 0x62: {                                                     /* Video IRQ Enable */
		const uint16_t old = VIDEO_IRQ_ENABLE & VIDEO_IRQ_STATUS;
		VIDEO_IRQ_ENABLE = data & 0x0007;
		const uint16_t changed = old ^ (VIDEO_IRQ_ENABLE & VIDEO_IRQ_STATUS);
		if (changed)
			check_video_irq(m);
		break;
	}
	case 0x63: {                                                     /* Video IRQ Acknowledge */
		const uint16_t old = VIDEO_IRQ_ENABLE & VIDEO_IRQ_STATUS;
		VIDEO_IRQ_STATUS &= ~data;
		const uint16_t changed = old ^ (VIDEO_IRQ_ENABLE & VIDEO_IRQ_STATUS);
		if (changed)
			check_video_irq(m);
		break;
	}
	case 0x70: V.regs[offset] = data & 0x3fff; break;                /* Sprite DMA Source */
	case 0x71: V.regs[offset] = data & 0x03ff; break;                /* Sprite DMA Dest */
	case 0x72: {                                                     /* Sprite DMA Length */
		const uint16_t length = data & 0x3ff;
		do_sprite_dma(m, length ? length : 0x400);
		break;
	}
	default:
		V.regs[offset] = data;
		break;
	}
}

void spg_video_vblank(Spg2xx *m, int state)
{
	if (!state) {
		VIDEO_IRQ_STATUS &= ~1;
		check_video_irq(m);
		return;
	}
	if (VIDEO_IRQ_ENABLE & 1) {
		VIDEO_IRQ_STATUS |= 1;
		check_video_irq(m);
	}
}

void spg_video_screenpos(Spg2xx *m)
{
	if (VIDEO_IRQ_ENABLE & 2) {
		VIDEO_IRQ_STATUS |= 2;
		check_video_irq(m);
	}
	spg_video_render_upto(m, spg_vpos(m));
	arm_screenpos(m);
}

void spg_xram_release(SpgXramSnap *s)
{
	if (s && --s->refs == 0)
		free(s);
}
