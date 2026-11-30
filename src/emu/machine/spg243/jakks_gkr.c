// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    JAKKS Pacific Game-Key Ready board logic (see jakks_gkr.h).

*****************************************************************************/
#include "jakks_gkr.h"
#include "../../api/vptv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIT(x, n) (((x) >> (n)) & 1)

/* Built-in profiles, from MAME's machine configurations and input ports (spg2xx_jakks_gkr.cpp):
 *   jakks_gkr_mv_i2c (jak_spdm): jakks_gkr_i2c + mem_map_1m, INPUT_PORTS jak_gkr_i2c
 *   jakks_gkr_sw_i2c (jak_sith): jakks_gkr_i2c + mem_map_2m + ADC 0,1 = JOYX, 2,3 = JOYY, INPUT_PORTS jak_sith_i2c
 *   jakks_gkr_1m_i2c / jakks_gkr_2m_i2c: generic variants with the jak_gkr_i2c inputs.
 * P1 order: up down left right A(B1) B(B2) C(B3) D(B4) menu. */
const GkrProfile gkr_profiles[] = {
	{ "jakks_gkr_mv_i2c", "spg243", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_mv_i2c (jak_spdm)", 0x0fffff, 1,
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_sw_i2c", "spg243-sw", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_sw_i2c (jak_sith)", 0x1fffff, 1,
	  { 0, 0, 0, 0, 0x0400, 0x0800, 0x0020, 0, 0x0020 }, 0x0008, { GKR_ADC_X, GKR_ADC_X, GKR_ADC_Y, GKR_ADC_Y }, 0x0800, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_1m_i2c", "spg243-1m", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_1m_i2c", 0x0fffff, 1,
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_2m_i2c", "spg243-2m", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_2m_i2c", 0x1fffff, 1,
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0 },
};
const int gkr_profile_count = (int)(sizeof(gkr_profiles) / sizeof(gkr_profiles[0]));

/* ---- driver spec strings ---- */

int gkr_profile_parse(const char *spec, GkrProfile *p)
{
	static const char *const keys[GKR_NBTN] = { "up", "down", "left", "right", "a", "b", "c", "d", "menu", "e", "f" };
	if (!spec || strncmp(spec, "gkr:", 4))
		return -1;
	memset(p, 0, sizeof(*p));
	p->map_mask = 0x3fffff;
	p->p3 = 0xffff;
	snprintf(p->id, sizeof(p->id), "gkr-driver");
	snprintf(p->short_name, sizeof(p->short_name), "spg243-drv");
	snprintf(p->source, sizeof(p->source), "installed driver");
	const char *s = spec + 4;
	while (*s) {
		char key[16], val[64];
		const char *eq = strchr(s, '='), *end = strchr(s, ';');
		if (!end)
			end = s + strlen(s);
		if (!eq || eq > end || eq - s >= (int)sizeof(key) || end - eq - 1 >= (int)sizeof(val))
			return -1;
		memcpy(key, s, (size_t)(eq - s));
		key[eq - s] = 0;
		memcpy(val, eq + 1, (size_t)(end - eq - 1));
		val[end - eq - 1] = 0;
		const unsigned long n = strtoul(val, NULL, 16);
		int known = 0;
		for (int i = 0; i < GKR_NBTN; i++)
			if (!strcmp(key, keys[i])) { p->btn[i] = (uint16_t)n; known = 1; }
		if (!strcmp(key, "map")) {
			known = 1;
			if (!strcmp(val, "1m")) p->map_mask = 0x0fffff;
			else if (!strcmp(val, "2m")) p->map_mask = 0x1fffff;
			else if (!strcmp(val, "4m")) p->map_mask = 0x3fffff;
			else return -1;
		} else if (!strcmp(key, "eeprom")) { known = 1; p->i2c = !strcmp(val, "4") ? 4 : val[0] == '1' ? 1 : 0; }
		else if (!strcmp(key, "p3")) { known = 1; p->p3 = (uint16_t)n; }
		else if (!strcmp(key, "center")) { known = 1; p->adc_center = (uint16_t)(n & 0x0fff); }
		else if (!strcmp(key, "adc")) {   /* 4 chars, channel 0..3: x, y or - */
			known = 1;
			for (int i = 0; i < 4 && val[i]; i++)
				p->adc[i] = val[i] == 'x' ? GKR_ADC_X : val[i] == 'y' ? GKR_ADC_Y : GKR_ADC_NONE;
		} else if (!strcmp(key, "pa")) { known = 1; p->porta_plain = !strcmp(val, "plain"); }
		else if (!strcmp(key, "p1")) { known = 1; p->p1_idle = (uint16_t)n; }
		else if (!strcmp(key, "low")) { known = 1; p->p1_low = (uint16_t)n; }
		else if (!strcmp(key, "p2")) { known = 1; p->p2 = (uint16_t)n; }
		else if (!strcmp(key, "xram")) { known = 1; p->xram_base = (uint32_t)n & 0x3fffff; }
		else if (!strcmp(key, "name")) {
			known = 1;
			snprintf(p->short_name, sizeof(p->short_name), "%.23s", val);
		}
		if (!known)
			return -1;
		s = *end ? end + 1 : end;
	}
	return 0;
}

/* ---- input ports ---- */

static int has_digital_stick(const GkrProfile *p) { return p->btn[GKR_UP] || p->btn[GKR_LEFT]; }
static int has_adc(const GkrProfile *p) { return p->adc[0] || p->adc[1] || p->adc[2] || p->adc[3]; }

void gkr_reset_inputs(JakksGkr *b)
{
	b->st.p1 = b->profile->p1_idle;
	b->st.dpad = 0;
	b->st.joy[0] = b->profile->adc_center;
	b->st.joy[1] = b->profile->adc_center;
}

void gkr_set_buttons(JakksGkr *b, unsigned in)
{
	static const unsigned logical[GKR_NBTN] = {
		VPTV_BTN_UP, VPTV_BTN_DOWN, VPTV_BTN_LEFT, VPTV_BTN_RIGHT,
		VPTV_BTN_A, VPTV_BTN_B, VPTV_BTN_C, VPTV_BTN_D, VPTV_BTN_MENU, VPTV_BTN_E, VPTV_BTN_F
	};
	uint16_t p1 = b->profile->p1_idle;
	for (int i = 0; i < GKR_NBTN; i++)
		if (in & logical[i]) {
			const uint16_t bit = b->profile->btn[i];
			p1 = (bit & b->profile->p1_low) ? (uint16_t)(p1 & ~bit) : (uint16_t)(p1 | bit);
		}
	b->st.p1 = p1;
	b->st.dpad = (uint16_t)(in & (VPTV_BTN_UP | VPTV_BTN_DOWN | VPTV_BTN_LEFT | VPTV_BTN_RIGHT));
}

void gkr_set_analog(JakksGkr *b, int axis, int value)
{
	if (axis < 0 || axis > 1)
		return;
	int v = (value + 32768) >> 4;   /* -> 0..0x0fff, PORT_MINMAX(0x0000,0x0fff) */
	if (v < 0) v = 0;
	if (v > 0x0fff) v = 0x0fff;
	b->st.joy[axis] = (uint16_t)v;
}

static uint16_t read_p3(JakksGkr *b)
{
	uint16_t v = b->profile->p3;
	if (b->profile->i2c)
		v = (uint16_t)((v & ~1u) | (i2cmem_read_sda(&b->st.eeprom) & 1));
	return v;
}

static uint16_t port_in(void *user, int port, uint16_t mask)
{
	JakksGkr *b = (JakksGkr *)user;
	(void)mask;
	switch (port) {
	case 0: /* jakks_porta_key_io_r (GKR) or base_porta_r (pa=plain) */
		if (b->profile->porta_plain || !b->st.porta_key_mode)
			return b->st.p1;
		return (uint16_t)((b->st.p1 & 0xfff0) | 0x000f);
	case 2: /* portc_in = P3 */
		return read_p3(b);
	default: /* GKR: portb_in not bound (devcb default 0); generic boards: P2 */
		return b->profile->p2;
	}
}

static void port_out(void *user, int port, uint16_t data, uint16_t mem_mask)
{
	JakksGkr *b = (JakksGkr *)user;
	switch (port) {
	case 0: /* jakks_porta_key_io_w: "only seen 0xffff and 0x0000 written here" */
		b->st.porta_key_mode = (data == 0xffff);
		break;
	case 2: /* gkr_portc_w, no cartridge: the board EEPROM */
		if (b->profile->i2c) {
			const uint16_t v = (uint16_t)(data | ~mem_mask);
			i2cmem_write_scl(&b->st.eeprom, BIT(v, 1));
			i2cmem_write_sda(&b->st.eeprom, BIT(v, 0));
		}
		break;
	default: /* jakks_portb_w: nothing */
		break;
	}
}

static uint16_t adc_in(void *user, int ch)
{
	JakksGkr *b = (JakksGkr *)user;
	const int axis = b->profile->adc[ch & 3];
	if (axis == GKR_ADC_NONE)
		return 0x0fff;              /* spg2xx_device m_adc_in default */
	/* layouts without a digital stick: the d-pad pushes the analog stick to its ends */
	if (!has_digital_stick(b->profile)) {
		const uint16_t d = b->st.dpad;
		if (axis == GKR_ADC_X && (d & (VPTV_BTN_LEFT | VPTV_BTN_RIGHT)))
			return (d & VPTV_BTN_LEFT) ? 0x0000 : 0x0fff;
		if (axis == GKR_ADC_Y && (d & (VPTV_BTN_UP | VPTV_BTN_DOWN)))
			return (d & VPTV_BTN_UP) ? 0x0000 : 0x0fff;
	}
	const uint16_t v = b->st.joy[axis == GKR_ADC_X ? 0 : 1];
	return v > 0x0fff ? 0x0fff : v;
}

void gkr_init(JakksGkr *b, const GkrProfile *p, SpgBoardHooks *hooks)
{
	memset(b, 0, sizeof(*b));
	b->profile = p;
	if (b->profile->i2c == 4)
		i2cmem_init_24c04(&b->st.eeprom);
	else
		i2cmem_init_24c16(&b->st.eeprom);
	gkr_reset_inputs(b);
	(void)has_adc;
	memset(hooks, 0, sizeof(*hooks));
	hooks->user = b;
	hooks->port_in = port_in;
	hooks->port_out = port_out;
	hooks->adc_in = adc_in;
}
