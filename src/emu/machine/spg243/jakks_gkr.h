// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    JAKKS Pacific TV Game "Game-Key Ready" boards (SPG24x, marked QL8041 /
    SPG240 / PAC300 on the units, SPG243 in MAME's documentation).
    Port of the board logic of MAME src/mame/tvgames/spg2xx_jakks_gkr.cpp
    (jakks_gkr_state) and src/mame/tvgames/spg2xx.cpp (spg2xx_game_state
    memory maps), MAME commit d2cacf0864f4687298864d91eefa7eeb76ce477e.

    The board variants are data (GkrProfile): address window, EEPROM, the
    bit of port A ("P1") for each control, the default of port C ("P3") and
    the ADC channels. Built-in profiles are below; installed drivers describe
    other sets with a "gkr:" spec string (docs/DRIVERS.md), generated from
    MAME's source by tools/mame2driver.

    Not emulated: the Game-Key cartridge slot (no key is inserted, as when
    MAME runs without a key).

*****************************************************************************/
#ifndef VPTV_JAKKS_GKR_H
#define VPTV_JAKKS_GKR_H

#include <stdint.h>
#include "../spg2xx/spg2xx.h"
#include "../i2cmem.h"

enum { GKR_UP, GKR_DOWN, GKR_LEFT, GKR_RIGHT, GKR_A, GKR_B, GKR_C, GKR_D, GKR_MENU, GKR_E, GKR_F, GKR_NBTN };
enum { GKR_ADC_NONE = 0, GKR_ADC_X, GKR_ADC_Y };

typedef struct {
	char id[24], short_name[24];
	char source[96];
	uint32_t map_mask;         /* mem_map_1m: 0x0fffff, mem_map_2m: 0x1fffff, mem_map_4m: 0x3fffff */
	int i2c;                   /* EEPROM on port C: 0 none, 1 = I2C_24C16 (GKR), 4 = I2C_24C04 (spg2xx_jakks.cpp) */
	uint16_t btn[GKR_NBTN];    /* P1 bit of each control (0 = not wired) */
	uint16_t p3;               /* P3 value with nothing pressed (bit 0 replaced by SDA when i2c) */
	uint8_t adc[4];            /* GKR_ADC_* per ADC channel */
	uint16_t adc_center;       /* JOYX/JOYY default */
	/* generic SPG24x boards (spg2xx_jakks.cpp, spg2xx.cpp spg2xx_game_state); all 0 on GKR */
	uint8_t porta_plain;       /* "pa=plain": base_porta_r returns P1 (no Game-Key mode) */
	uint16_t p1_idle;          /* "p1=": P1 with nothing pressed (IP_ACTIVE_LOW fields read 1) */
	uint16_t p1_low;           /* "low=": controls wired active low (pressed clears the bit) */
	uint16_t p2;               /* "p2=": port B (P2) value */
	uint32_t xram_base;        /* "xram=": battery-backed RAM from this word address to 0x3fffff (0 = none) */
} GkrProfile;

typedef struct {
	uint16_t p1;              /* IPT state of port "P1" (active high) */
	uint16_t joy[2];          /* stick 0..0x0fff */
	uint16_t porta_key_mode;  /* m_porta_key_mode */
	uint16_t dpad;            /* logical directions, drive the ADC when the layout has no digital stick */
	I2cMem eeprom;
} GkrState;

typedef struct {
	const GkrProfile *profile;
	GkrState st;
} JakksGkr;

extern const GkrProfile gkr_profiles[];
extern const int gkr_profile_count;

/* "gkr:map=1m;eeprom=1;up=8000;...;name=..." -> profile. 0 = ok, -1 = syntax error */
int gkr_profile_parse(const char *spec, GkrProfile *out);

void gkr_init(JakksGkr *b, const GkrProfile *p, SpgBoardHooks *hooks);
void gkr_reset_inputs(JakksGkr *b);
void gkr_set_buttons(JakksGkr *b, unsigned logical);   /* VPTV_BTN_* */
void gkr_set_analog(JakksGkr *b, int axis, int value); /* -32768..32767 */

#endif
