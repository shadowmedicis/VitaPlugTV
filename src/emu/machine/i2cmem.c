// license:BSD-3-Clause
// copyright-holders:smf
/*****************************************************************************

    I2C serial EEPROM - port of MAME src/devices/machine/i2cmem.cpp
    (MAME commit d2cacf0864f4687298864d91eefa7eeb76ce477e).

*****************************************************************************/
#include "i2cmem.h"

#include <string.h>

enum { STATE_IDLE, STATE_DEVSEL, STATE_ADDRESSHIGH, STATE_ADDRESSLOW, STATE_DATAIN, STATE_READSELACK, STATE_DATAOUT, STATE_RESET };
#define DEVSEL_RW       1
#define DEVSEL_ADDRESS  0xfe

static int address_mask(const I2cMem *e) { return (int)e->data_size - 1; }
static int skip_addresshigh(const I2cMem *e) { return e->data_size <= 0x800; }
static int data_offset(const I2cMem *e) { return e->byteaddr & address_mask(e); }

static int select_device(const I2cMem *e)
{
	const int device = (e->slave_address & 0xf0) | (e->e2 << 3) | (e->e1 << 2) | (e->e0 << 1);
	const int mask = DEVSEL_ADDRESS & ~(skip_addresshigh(e) ? address_mask(e) >> 7 : 0);
	return (e->devsel & mask) == (device & mask);
}

static void init_size(I2cMem *e, uint32_t size)
{
	memset(e, 0, sizeof(*e));
	e->read_page_size = 0;
	e->write_page_size = 16;
	e->data_size = size;
	e->slave_address = 0xa0;   /* I2CMEM_SLAVE_ADDRESS */
	e->sdar = 1;
	e->state = STATE_IDLE;
	memset(e->data, 0xff, e->data_size);
}

/* i2c_24c16_device: i2cmem_device(..., 0, 16, 0x800) */
void i2cmem_init_24c16(I2cMem *e) { init_size(e, 0x800); }
/* i2c_24c04_device: i2cmem_device(..., 0, 16, 0x200) (spg2xx_jakks.cpp boards) */
void i2cmem_init_24c04(I2cMem *e) { init_size(e, 0x200); }
/* i2c_24c08_device: i2cmem_device(..., 0, 16, 0x400) (Hasbro boards in spg2xx.cpp) */
void i2cmem_init_24c08(I2cMem *e) { init_size(e, 0x400); }
/* i2c_24c02_device: i2cmem_device(..., 0, 8, 0x100) */
void i2cmem_init_24c02(I2cMem *e) { init_size(e, 0x100); e->write_page_size = 8; }

void i2cmem_write_sda(I2cMem *e, int state)
{
	state &= 1;
	if (e->sdaw == state)
		return;
	e->sdaw = state;
	if (e->scl && e->sdar) {
		if (e->sdaw) { /* stop */
			if (e->page_written_size > 0) {
				const int base = data_offset(e);
				const int root = base & ~((int)e->write_page_size - 1);
				for (int i = 0; i < e->page_written_size; i++)
					e->data[root | ((base + i) & ((int)e->write_page_size - 1))] = e->page[i];
				e->page_written_size = 0;
				e->dirty = 1;
			}
			e->state = STATE_IDLE;
		} else { /* start */
			e->state = STATE_DEVSEL;
			e->bits = 0;
		}
	}
}

void i2cmem_write_scl(I2cMem *e, int state)
{
	if (e->scl == state)
		return;
	e->scl = state;
	switch (e->state) {
	case STATE_DEVSEL:
	case STATE_ADDRESSHIGH:
	case STATE_ADDRESSLOW:
	case STATE_DATAIN:
		if (e->bits < 8) {
			if (e->scl) {
				e->shift = ((e->shift << 1) | e->sdaw) & 0xff;
				e->bits++;
			}
		} else {
			if (e->scl) {
				e->bits++;
			} else {
				if (e->bits == 8) {
					switch (e->state) {
					case STATE_DEVSEL:
						e->devsel = e->shift;
						if (e->devsel == 0) {
							e->state = STATE_RESET;   /* !m_devsel_address_low */
						} else if (!select_device(e)) {
							e->state = STATE_IDLE;
						} else if ((e->devsel & DEVSEL_RW) == 0) {
							e->state = skip_addresshigh(e) ? STATE_ADDRESSLOW : STATE_ADDRESSHIGH;
						} else {
							e->state = STATE_READSELACK;
						}
						break;
					case STATE_ADDRESSHIGH:
						e->addresshigh = e->shift;
						e->state = STATE_ADDRESSLOW;
						break;
					case STATE_ADDRESSLOW:
						e->byteaddr = e->shift | (skip_addresshigh(e) ? ((e->devsel & DEVSEL_ADDRESS) << 7) & address_mask(e) : e->addresshigh << 8);
						e->page_offset = 0;
						e->page_written_size = 0;
						e->state = STATE_DATAIN;
						break;
					case STATE_DATAIN:
						if (e->wc) {
							e->state = STATE_IDLE;   /* "write not enabled" */
						} else if (e->write_page_size > 0) {
							e->page[e->page_offset] = (uint8_t)e->shift;
							e->page_offset++;
							if (e->page_offset == (int)e->write_page_size)
								e->page_offset = 0;
							e->page_written_size++;
							if (e->page_written_size > (int)e->write_page_size)
								e->page_written_size = (int)e->write_page_size;
						} else {
							e->data[data_offset(e)] = (uint8_t)e->shift;
							e->byteaddr++;
							e->dirty = 1;
						}
						break;
					}
					if (e->state != STATE_IDLE)
						e->sdar = 0;
				} else {
					e->bits = 0;
					e->sdar = 1;
				}
			}
		}
		break;

	case STATE_READSELACK:
		e->bits = 0;
		e->state = STATE_DATAOUT;
		break;

	case STATE_DATAOUT:
		if (e->bits < 8) {
			if (e->scl) {
				e->bits++;
			} else {
				if (e->bits == 0) {
					e->shift = e->data[data_offset(e)];
					e->byteaddr = (e->byteaddr & ~((int)e->read_page_size - 1)) | ((e->byteaddr + 1) & ((int)e->read_page_size - 1));
				}
				e->sdar = (e->shift >> 7) & 1;
				e->shift = (e->shift << 1) & 0xff;
			}
		} else {
			if (e->scl) {
				if (e->sdaw)
					e->state = STATE_IDLE;
				e->bits = 0;
			} else {
				e->sdar = 1;
			}
		}
		break;

	case STATE_RESET:
		if (e->scl) {
			if (e->bits > 8) {
				e->state = STATE_IDLE;
				e->sdar = 1;
			}
			e->bits++;
		}
		break;
	}
}

int i2cmem_read_sda(const I2cMem *e)
{
	int res = e->sdar & 1;
	if (e->state == STATE_IDLE)
		res = e->sdaw & 1;
	return res;
}
