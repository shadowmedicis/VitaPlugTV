// license:BSD-3-Clause
// copyright-holders:smf
/*****************************************************************************

    I2C serial EEPROM (24Cxx) - C port for VitaPlugTV of MAME
    src/devices/machine/i2cmem.cpp (bit-banged SDA/SCL state machine).
    Only the configurations used by VitaPlugTV are exposed (24C16, 24C08, 24C04, 24C02).

*****************************************************************************/
#ifndef VPTV_I2CMEM_H
#define VPTV_I2CMEM_H

#include <stdint.h>

#define I2CMEM_MAX_SIZE  0x800
#define I2CMEM_MAX_PAGE  16

typedef struct {
	uint8_t data[I2CMEM_MAX_SIZE];
	uint8_t page[I2CMEM_MAX_PAGE];
	uint32_t data_size, read_page_size, write_page_size;
	int slave_address;
	int scl, sdaw, e0, e1, e2, wc, sdar;
	int state, bits, shift, devsel, addresshigh, byteaddr, page_offset, page_written_size;
	int dirty;   /* set when a write changed the contents (VitaPlugTV: NVRAM flush hint) */
} I2cMem;

void i2cmem_init_24c16(I2cMem *e);   /* contents = 0xff (nvram_default) */
void i2cmem_init_24c04(I2cMem *e);
void i2cmem_init_24c08(I2cMem *e);
void i2cmem_init_24c02(I2cMem *e);
void i2cmem_write_sda(I2cMem *e, int state);
void i2cmem_write_scl(I2cMem *e, int state);
int  i2cmem_read_sda(const I2cMem *e);

#endif
