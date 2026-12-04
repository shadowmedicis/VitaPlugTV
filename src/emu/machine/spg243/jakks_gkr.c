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
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_sw_i2c", "spg243-sw", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_sw_i2c (jak_sith)", 0x1fffff, 1,
	  { 0, 0, 0, 0, 0x0400, 0x0800, 0x0020, 0, 0x0020 }, 0x0008, { GKR_ADC_X, GKR_ADC_X, GKR_ADC_Y, GKR_ADC_Y }, 0x0800, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_1m_i2c", "spg243-1m", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_1m_i2c", 0x0fffff, 1,
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
	{ "jakks_gkr_2m_i2c", "spg243-2m", "MAME spg2xx_jakks_gkr.cpp jakks_gkr_2m_i2c", 0x1fffff, 1,
	  { 0x8000, 0x4000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0020 }, 0xffff, { 0, 0, 0, 0 }, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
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
		} else if (!strcmp(key, "eeprom")) {
			known = 1;
			if (!strcmp(val, "66")) p->e93 = 1;
			else p->i2c = !strcmp(val, "4") ? 4 : !strcmp(val, "8") ? 8 : !strcmp(val, "2") ? 2 : val[0] == '1' ? 1 : 0;
		} else if (!strcmp(key, "i2c")) {
			known = 1;
			if (!strcmp(val, "a") || !strcmp(val, "b")) p->i2c_port = val[0];
			else if (strcmp(val, "c")) return -1;
		}
		else if (!strcmp(key, "p3")) { known = 1; p->p3 = (uint16_t)n; }
		else if (!strcmp(key, "m3")) { known = 1; p->menu_p3 = (uint16_t)n; }
		else if (!strcmp(key, "center")) { known = 1; p->adc_center = (uint16_t)(n & 0x0fff); }
		else if (!strcmp(key, "adc")) {   /* 4 chars, channel 0..3: x, y or - */
			known = 1;
			for (int i = 0; i < 4 && val[i]; i++)
				p->adc[i] = val[i] == 'x' ? GKR_ADC_X : val[i] == 'y' ? GKR_ADC_Y : val[i] == '0' ? GKR_ADC_ZERO
					: val[i] == 'p' ? GKR_ADC_PLUNGER : GKR_ADC_NONE;
		} else if (!strcmp(key, "pa")) { known = 1; p->porta_plain = !strcmp(val, "plain"); }
		else if (!strcmp(key, "p1")) { known = 1; p->p1_idle = (uint16_t)n; }
		else if (!strcmp(key, "low")) { known = 1; p->p1_low = (uint16_t)n; }
		else if (!strcmp(key, "p2")) { known = 1; p->p2 = (uint16_t)n; }
		else if (!strcmp(key, "xram")) { known = 1; p->xram_base = (uint32_t)n & 0x3fffff; }
		else if (!strcmp(key, "soc")) {
			known = 1;
			if (!strcmp(val, "110")) p->soc = 110;
			else if (!strcmp(val, "28x")) p->soc = 280;
			else if (strcmp(val, "24x")) return -1;
		} else if (!strcmp(key, "pal")) {
			known = 1;
			p->pal = val[0] == '1';
		} else if (!strcmp(key, "port")) {
			known = 1;
			if (!strcmp(val, "b")) p->btn_port = 1;
			else if (strcmp(val, "a")) return -1;
		}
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
static uint16_t controls_idle(const GkrProfile *p) { return p->btn_port ? p->p2 : p->p1_idle; }
static int has_adc(const GkrProfile *p) { return p->adc[0] || p->adc[1] || p->adc[2] || p->adc[3]; }

void gkr_reset_inputs(JakksGkr *b)
{
	b->st.p1 = controls_idle(b->profile);
	b->st.dpad = 0;
	b->st.plunger = 0;
	b->st.joy[0] = b->profile->adc_center;
	b->st.joy[1] = b->profile->adc_center;
}

void gkr_set_buttons(JakksGkr *b, unsigned in)
{
	static const unsigned logical[GKR_NBTN] = {
		VPTV_BTN_UP, VPTV_BTN_DOWN, VPTV_BTN_LEFT, VPTV_BTN_RIGHT,
		VPTV_BTN_A, VPTV_BTN_B, VPTV_BTN_C, VPTV_BTN_D, VPTV_BTN_MENU, VPTV_BTN_E, VPTV_BTN_F
	};
	uint16_t p1 = controls_idle(b->profile);   /* st.p1: the port that holds the controls */
	for (int i = 0; i < GKR_NBTN; i++)
		if (in & logical[i]) {
			const uint16_t bit = b->profile->btn[i];
			p1 = (bit & b->profile->p1_low) ? (uint16_t)(p1 & ~bit) : (uint16_t)(p1 | bit);
		}
	b->st.p1 = p1;
	b->st.dpad = (uint16_t)(in & (VPTV_BTN_UP | VPTV_BTN_DOWN | VPTV_BTN_LEFT | VPTV_BTN_RIGHT | VPTV_BTN_MENU));
	/* plunger on the d-pad (called once per frame): pulled progressively like MAME's pedal
	 * (PORT_KEYDELTA), released at once (PORT_CENTERDELTA(255)); Classic Arcade Pinball ignores
	 * a pull that jumps straight to the end */
	if (in & VPTV_BTN_DOWN)
		b->st.plunger = (uint16_t)(b->st.plunger + 16 > 0xff ? 0xff : b->st.plunger + 16);
	else
		b->st.plunger = 0;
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
	const uint16_t m3 = b->profile->menu_p3;
	if (m3 && (b->st.dpad & VPTV_BTN_MENU))
		v = (b->profile->p3 & m3) ? (uint16_t)(v & ~m3) : (uint16_t)(v | m3);
	if (b->profile->i2c && !b->profile->i2c_port)
		v = (uint16_t)((v & ~1u) | (i2cmem_read_sda(&b->st.eeprom) & 1));
	return v;
}

static uint16_t with_sda(JakksGkr *b, uint16_t v, char port)
{
	if (b->profile->i2c && b->profile->i2c_port == port)   /* lpetshop / swclone porta_r: bit 0 = SDA */
		v = (uint16_t)((v & ~1u) | (i2cmem_read_sda(&b->st.eeprom) & 1));
	return v;
}

static uint16_t port_a(JakksGkr *b)
{
	if (b->profile->e93)   /* whacmole_porta_r: only DO, on bit 3 */
		return (uint16_t)(eeprom93_do_read(&b->st.e93, spg_time(b->spg)) << 3);
	if (b->profile->btn_port)
		return b->profile->p1_idle;
	if (b->profile->porta_plain || !b->st.porta_key_mode)
		return b->st.p1;
	return (uint16_t)((b->st.p1 & 0xfff0) | 0x000f);
}

static uint16_t port_in(void *user, int port, uint16_t mask)
{
	JakksGkr *b = (JakksGkr *)user;
	(void)mask;
	switch (port) {
	case 0: /* jakks_porta_key_io_r (GKR) or base_porta_r (pa=plain) */
		return with_sda(b, port_a(b), 'a');
	case 2: /* portc_in = P3 */
		return read_p3(b);
	default: /* GKR: portb_in not bound (devcb default 0); generic boards: P2 */
		return with_sda(b, b->profile->btn_port ? b->st.p1 : b->profile->p2, 'b');
	}
}

/* I2C lines written on a port: bits the CPU does not drive are left alone (BIT(mem_mask, n)) */
static void i2c_out(JakksGkr *b, uint16_t data, uint16_t mem_mask)
{
	if (BIT(mem_mask, 1))
		i2cmem_write_scl(&b->st.eeprom, BIT(data, 1));
	if (BIT(mem_mask, 0))
		i2cmem_write_sda(&b->st.eeprom, BIT(data, 0));
}

static void port_out(void *user, int port, uint16_t data, uint16_t mem_mask)
{
	JakksGkr *b = (JakksGkr *)user;
	switch (port) {
	case 0: /* jakks_porta_key_io_w: "only seen 0xffff and 0x0000 written here" */
		b->st.porta_key_mode = (data == 0xffff);
		if (b->profile->e93) {   /* whacmole_porta_w */
			const uint64_t now = spg_time(b->spg);
			eeprom93_di_write(&b->st.e93, BIT(data, 2));
			eeprom93_cs_write(&b->st.e93, BIT(data, 0), now);
			eeprom93_clk_write(&b->st.e93, BIT(data, 1), now);
		} else if (b->profile->i2c && b->profile->i2c_port == 'a')
			i2c_out(b, data, mem_mask);
		break;
	case 2: /* gkr_portc_w, no cartridge: the board EEPROM */
		if (b->profile->i2c && !b->profile->i2c_port) {
			const uint16_t v = (uint16_t)(data | ~mem_mask);
			i2cmem_write_scl(&b->st.eeprom, BIT(v, 1));
			i2cmem_write_sda(&b->st.eeprom, BIT(v, 0));
		}
		break;
	default: /* jakks_portb_w: nothing */
		if (b->profile->i2c && b->profile->i2c_port == 'b')
			i2c_out(b, data, mem_mask);
		break;
	}
}

static uint16_t adc_in(void *user, int ch)
{
	JakksGkr *b = (JakksGkr *)user;
	const int axis = b->profile->adc[ch & 3];
	if (axis == GKR_ADC_NONE)
		return 0x0fff;              /* spg2xx_device m_adc_in default */
	if (axis == GKR_ADC_ZERO)
		return 0;
	if (axis == GKR_ADC_PLUNGER) {  /* spg110_game_state::plunger_r: JOYY_REAL (0..255) << 2 */
		int pull = ((int)b->st.joy[1] - 0x0800) >> 3;   /* stick pulled down from the centre */
		if (b->st.plunger > pull)
			pull = b->st.plunger;
		return (uint16_t)((pull < 0 ? 0 : pull > 0xff ? 0xff : pull) << 2);
	}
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
	if (p->e93)
		eeprom93_init_93c66(&b->st.e93, SPG_CLOCK);
	else if (p->i2c == 4)
		i2cmem_init_24c04(&b->st.eeprom);
	else if (p->i2c == 8)
		i2cmem_init_24c08(&b->st.eeprom);
	else if (p->i2c == 2)
		i2cmem_init_24c02(&b->st.eeprom);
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
