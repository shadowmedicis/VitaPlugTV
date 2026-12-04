// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*****************************************************************************

    Serial (Microwire) EEPROM 93Cxx, 16-bit organisation - C port for
    VitaPlugTV of MAME src/devices/machine/eepromser.cpp (eeprom_serial_93cxx
    device, streaming reads) and eeprom.cpp (eeprom_base_device: cell
    storage, write / erase cycle times), MAME master 64479efb.

    Only what the SPG24x boards use is exposed: the 93C66 (256 x 16 bits,
    8 address bits) of the Hasbro boards (MAME spg2xx_game_hasbro_93lc66).
    Time is given by the caller (Q16 CPU cycles of the SoC clock): the chip
    is busy for the MAME write / erase cycle times after a write.

*****************************************************************************/
#ifndef VPTV_EEPROM93_H
#define VPTV_EEPROM93_H

#include <stdint.h>

#define EEPROM93_MAX_BYTES 0x400

typedef struct {
	uint8_t data[EEPROM93_MAX_BYTES];   /* cells, 16-bit little endian (MAME nvram layout) */
	uint64_t completion_time;           /* Q16 cycles: busy until then */
	uint64_t last_cs_rising_edge_time;
	uint64_t op_time[4];                /* write, write all, erase, erase all (Q16 cycles) */
	uint32_t shift_register;
	int32_t address_bits, data_bytes;
	int32_t state, cs, clk, di, locked;
	int32_t bits_accum, command_address_accum, command, address;
	int32_t dirty;                      /* set when a write changed the contents (NVRAM flush hint) */
} Eeprom93;

/* 93C66 16-bit; clock_hz converts the MAME cycle times; contents = 0xffff (nvram_default) */
void eeprom93_init_93c66(Eeprom93 *e, uint32_t clock_hz);
void eeprom93_cs_write(Eeprom93 *e, int state, uint64_t now);
void eeprom93_clk_write(Eeprom93 *e, int state, uint64_t now);
void eeprom93_di_write(Eeprom93 *e, int state);
int  eeprom93_do_read(const Eeprom93 *e, uint64_t now);
uint32_t eeprom93_size(const Eeprom93 *e);   /* bytes */

#endif
