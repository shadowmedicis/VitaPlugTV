// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC peripheral emulation (System DMA)
    Port of MAME src/devices/machine/spg2xx_sysdma.cpp.

*****************************************************************************/
#include "spg2xx.h"

#include <string.h>

#define D (m->st.dma)

void spg_dma_reset(Spg2xx *m)
{
	memset(D.regs, 0, sizeof(D.regs));
}

uint16_t spg_dma_r(Spg2xx *m, uint32_t offset)
{
	offset &= 3;
	if (offset == 2) /* DMA Length reads 0 */
		return 0;
	return D.regs[offset];
}

static void do_cpu_dma(Spg2xx *m, uint32_t len)
{
	uint32_t src = ((uint32_t)(D.regs[1] & 0x3f) << 16) | D.regs[0];
	const uint32_t dst = D.regs[3] & 0x3fff;
	for (uint32_t j = 0; j < len; j++)
		spg2xx_write(m, (dst + j) & 0x3fff, spg2xx_read(m, src + j));
	src += len;
	D.regs[0] = (uint16_t)src;
	D.regs[1] = (src >> 16) & 0x3f;
	D.regs[2] = 0;
	D.regs[3] = (dst + len) & 0x3fff;
}

void spg_dma_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	offset &= 3;
	switch (offset) {
	case 2: /* DMA Length: "jak_dora writes 0xffff here ... such writes can't be valid" */
		if (!(data & 0xc000))
			do_cpu_dma(m, data);
		break;
	default:
		D.regs[offset] = data;
		break;
	}
}
