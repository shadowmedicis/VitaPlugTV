// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC peripheral emulation (Audio / SPU)
    Port of MAME src/devices/machine/spg2xx_audio.cpp (spg2xx_audio_device)
    with the IMA ADPCM decoder of src/devices/sound/imaadpcm.cpp
    (license:BSD-3-Clause, copyright-holders:Andrew Gardner, Aaron Giles).

    The MAME sound stream runs at 281250/4 Hz; here one stereo sample is
    produced per SPG_EV_AUDIO event (same rate), together with the beat
    counter tick that MAME runs on a timer of the same period.

*****************************************************************************/
#include "../machine/spg2xx/spg2xx.h"

#include <math.h>
#include <string.h>

#define A  (m->st.audio)

enum { /* per channel, audio write offset 0x000 */
	AUDIO_WAVE_ADDR = 0x000,
	AUDIO_MODE = 0x001,
	AUDIO_LOOP_ADDR = 0x002,
	AUDIO_PAN_VOL = 0x003,
	AUDIO_ENVELOPE0 = 0x004,
	AUDIO_ENVELOPE_DATA = 0x005,
	AUDIO_ENVELOPE1 = 0x006,
	AUDIO_ENVELOPE_ADDR_HIGH = 0x007,
	AUDIO_ENVELOPE_ADDR = 0x008,
	AUDIO_WAVE_DATA_PREV = 0x009,
	AUDIO_ENVELOPE_LOOP_CTRL = 0x00a,
	AUDIO_WAVE_DATA = 0x00b,
	AUDIO_ADPCM_SEL = 0x00d,

	AUDIO_WADDR_HIGH_MASK = 0x003f,
	AUDIO_LADDR_HIGH_MASK = 0x0fc0, AUDIO_LADDR_HIGH_SHIFT = 6,
	AUDIO_TONE_MODE_MASK = 0x3000, AUDIO_TONE_MODE_SHIFT = 12,
	AUDIO_TONE_MODE_HW_ONESHOT = 1,
	AUDIO_16M_MASK = 0x4000,
	AUDIO_ADPCM_MASK = 0x8000,
	AUDIO_PAN_VOL_MASK = 0x7f7f, AUDIO_VOLUME_MASK = 0x007f, AUDIO_PAN_MASK = 0x7f00, AUDIO_PAN_SHIFT = 8,
	AUDIO_ENVELOPE_INC_MASK = 0x007f, AUDIO_ENVELOPE_SIGN_MASK = 0x0080,
	AUDIO_ENVELOPE_TARGET_MASK = 0x7f00, AUDIO_ENVELOPE_TARGET_SHIFT = 8,
	AUDIO_ENVELOPE_DATA_MASK = 0xff7f, AUDIO_EDD_MASK = 0x007f,
	AUDIO_ENVELOPE_COUNT_MASK = 0xff00, AUDIO_ENVELOPE_COUNT_SHIFT = 8,
	AUDIO_ENVELOPE_LOAD_MASK = 0x00ff, AUDIO_ENVELOPE_RPT_MASK = 0x0100,
	AUDIO_ENVELOPE_RPCNT_MASK = 0xfe00, AUDIO_ENVELOPE_RPCNT_SHIFT = 9,
	AUDIO_EADDR_HIGH_MASK = 0x003f,
	AUDIO_EAOFFSET_MASK = 0x01ff, AUDIO_RAMPDOWN_OFFSET_MASK = 0xfe00, AUDIO_RAMPDOWN_OFFSET_SHIFT = 9,
	AUDIO_ADPCM_SEL_MASK = 0xfe00, AUDIO_ADPCM36_MASK = 0x8000,
};

enum { /* per channel, audio write offset 0x200 */
	AUDIO_PHASE_HIGH = 0x000, AUDIO_PHASE_HIGH_MASK = 0x0007,
	AUDIO_PHASE_ACCUM_HIGH = 0x001, AUDIO_PHASE_ACCUM_HIGH_MASK = 0x0007,
	AUDIO_TARGET_PHASE_HIGH = 0x002, AUDIO_TARGET_PHASE_HIGH_MASK = 0x0007,
	AUDIO_RAMP_DOWN_CLOCK = 0x003, AUDIO_RAMP_DOWN_CLOCK_MASK = 0x0007,
	AUDIO_PHASE = 0x004,
	AUDIO_PHASE_ACCUM = 0x005,
	AUDIO_TARGET_PHASE = 0x006,
	AUDIO_PHASE_CTRL = 0x007,
	AUDIO_CHAN_OFFSET_MASK = 0xf0f,
};

enum { /* audio write offset 0x400 */
	AUDIO_CHANNEL_ENABLE = 0x000,
	AUDIO_MAIN_VOLUME = 0x001, AUDIO_MAIN_VOLUME_MASK = 0x007f,
	AUDIO_CHANNEL_FIQ_ENABLE = 0x002,
	AUDIO_CHANNEL_FIQ_STATUS = 0x003,
	AUDIO_BEAT_BASE_COUNT = 0x004, AUDIO_BEAT_BASE_COUNT_MASK = 0x07ff,
	AUDIO_BEAT_COUNT = 0x005, AUDIO_BEAT_COUNT_MASK = 0x3fff, AUDIO_BIS_MASK = 0x4000, AUDIO_BIE_MASK = 0x8000,
	AUDIO_ENVCLK0 = 0x006, AUDIO_ENVCLK0_HIGH = 0x007,
	AUDIO_ENVCLK1 = 0x008, AUDIO_ENVCLK1_HIGH = 0x009,
	AUDIO_ENV_RAMP_DOWN = 0x00a,
	AUDIO_CHANNEL_STOP = 0x00b,
	AUDIO_CHANNEL_ZERO_CROSS = 0x00c,
	AUDIO_CONTROL = 0x00d, AUDIO_CONTROL_MASK = 0x9fe8, AUDIO_CONTROL_NOINT_MASK = 0x0200,
	AUDIO_CONTROL_VOLSEL_MASK = 0x00c0, AUDIO_CONTROL_VOLSEL_SHIFT = 6,
	AUDIO_COMPRESS_CTRL = 0x00e,
	AUDIO_CHANNEL_STATUS = 0x00f,
	AUDIO_WAVE_IN_L = 0x010, AUDIO_WAVE_IN_R = 0x011,
	AUDIO_WAVE_OUT_L = 0x012, AUDIO_WAVE_OUT_R = 0x013,
	AUDIO_CHANNEL_REPEAT = 0x014,
	AUDIO_CHANNEL_ENV_MODE = 0x015,
	AUDIO_CHANNEL_TONE_RELEASE = 0x016,
	AUDIO_CHANNEL_ENV_IRQ = 0x017,
	AUDIO_CHANNEL_PITCH_BEND = 0x018,
	AUDIO_SOFT_PHASE = 0x019,
	AUDIO_ATTACK_RELEASE = 0x01a,
	AUDIO_EQ_CUTOFF10 = 0x01b, AUDIO_EQ_CUTOFF32 = 0x01c, AUDIO_EQ_GAIN10 = 0x01d, AUDIO_EQ_GAIN32 = 0x01e,
	AUDIO_EQ_MASK = 0x7f7f,
};

#define CH(c, reg) A.regs[((c) << 4) | (reg)]
#define PH(c, reg) A.phase_regs[((c) << 4) | (reg)]

/* ---------------------------------------------------- IMA ADPCM ------ */

static int s_diff_lookup[89 * 16];
static int s_tables_computed;
static const int8_t s_index_shift[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static void ima_compute_tables(void)
{
	if (s_tables_computed)
		return;
	s_tables_computed = 1;
	static const int8_t nbl2bit[16][4] = {
		{ 1, 0, 0, 0}, { 1, 0, 0, 1}, { 1, 0, 1, 0}, { 1, 0, 1, 1},
		{ 1, 1, 0, 0}, { 1, 1, 0, 1}, { 1, 1, 1, 0}, { 1, 1, 1, 1},
		{-1, 0, 0, 0}, {-1, 0, 0, 1}, {-1, 0, 1, 0}, {-1, 0, 1, 1},
		{-1, 1, 0, 0}, {-1, 1, 0, 1}, {-1, 1, 1, 0}, {-1, 1, 1, 1}
	};
	for (int step = -8; step <= 80; step++) {
		double f = floor(16.0 * pow(11.0 / 10.0, (double)step));
		int stepval = (int)(f < 32767. ? f : 32767.);
		if (step == -5 || step == -4)
			stepval++;
		for (int nib = 0; nib < 16; nib++)
			s_diff_lookup[(step + 8) * 16 + nib] = nbl2bit[nib][0] *
				(stepval * nbl2bit[nib][1] + stepval / 2 * nbl2bit[nib][2] + stepval / 4 * nbl2bit[nib][3] + stepval / 8);
	}
}

static void ima_reset(SpgImaAdpcm *s) { s->signal = s->loop_signal = 0; s->step = s->loop_step = 0; s->saved = 0; }

static int16_t ima_clock(SpgImaAdpcm *s, uint8_t nibble)
{
	s->signal += s_diff_lookup[s->step * 16 + (nibble & 15)];
	if (s->signal > 32767) s->signal = 32767;
	else if (s->signal < -32768) s->signal = -32768;
	s->step += s_index_shift[nibble & 7];
	if (s->step > 88) s->step = 88;
	else if (s->step < 0) s->step = 0;
	return (int16_t)s->signal;
}

/* ------------------------------------------------------- getters ----- */

static inline int chan_status(Spg2xx *m, int c) { return (A.ctrl_regs[AUDIO_CHANNEL_STATUS] >> c) & 1; }
static inline uint16_t tone_mode(Spg2xx *m, int c) { return (CH(c, AUDIO_MODE) & AUDIO_TONE_MODE_MASK) >> AUDIO_TONE_MODE_SHIFT; }
/* spg110_audio_device: get_16bit_bit() = 1, get_adpcm_bit() = 0, get_phase() = channel register 0xe.
 * s110 is a constant in each copy of the sample path (spg_audio_tick picks the copy once per tick) */
static inline int bit16(Spg2xx *m, int c, const int s110) { return (s110 || (CH(c, AUDIO_MODE) & AUDIO_16M_MASK)) ? 1 : 0; }
static inline int adpcm_bit(Spg2xx *m, int c, const int s110) { return (!s110 && (CH(c, AUDIO_MODE) & AUDIO_ADPCM_MASK)) ? 1 : 0; }
static inline int adpcm36_bit(Spg2xx *m, int c) { return (CH(c, AUDIO_ADPCM_SEL) & AUDIO_ADPCM36_MASK) ? 1 : 0; }
static inline uint16_t get_volume(Spg2xx *m, int c) { return CH(c, AUDIO_PAN_VOL) & AUDIO_VOLUME_MASK; }
static inline uint16_t get_pan(Spg2xx *m, int c) { return (CH(c, AUDIO_PAN_VOL) & AUDIO_PAN_MASK) >> AUDIO_PAN_SHIFT; }
static inline uint16_t env_inc(Spg2xx *m, int c) { return CH(c, AUDIO_ENVELOPE0) & AUDIO_ENVELOPE_INC_MASK; }
static inline int env_sign(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE0) & AUDIO_ENVELOPE_SIGN_MASK) ? 1 : 0; }
static inline uint16_t env_target(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE0) & AUDIO_ENVELOPE_TARGET_MASK) >> AUDIO_ENVELOPE_TARGET_SHIFT; }
static inline uint16_t get_edd(Spg2xx *m, int c) { return CH(c, AUDIO_ENVELOPE_DATA) & AUDIO_EDD_MASK; }
static inline uint16_t env_count(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE_DATA) & AUDIO_ENVELOPE_COUNT_MASK) >> AUDIO_ENVELOPE_COUNT_SHIFT; }
static inline void set_edd(Spg2xx *m, int c, uint8_t edd) { CH(c, AUDIO_ENVELOPE_DATA) = (uint16_t)((CH(c, AUDIO_ENVELOPE_DATA) & ~AUDIO_EDD_MASK) | edd); }
static inline void set_env_count(Spg2xx *m, int c, uint16_t count) { CH(c, AUDIO_ENVELOPE_DATA) = (uint16_t)(get_edd(m, c) | (count << AUDIO_ENVELOPE_COUNT_SHIFT)); }
static inline uint16_t env_load(Spg2xx *m, int c) { return CH(c, AUDIO_ENVELOPE1) & AUDIO_ENVELOPE_LOAD_MASK; }
static inline int env_repeat_bit(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE1) & AUDIO_ENVELOPE_RPT_MASK) ? 1 : 0; }
static inline uint16_t env_repeat_count(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE1) & AUDIO_ENVELOPE_RPCNT_MASK) >> AUDIO_ENVELOPE_RPCNT_SHIFT; }
static inline void set_env_repeat_count(Spg2xx *m, int c, uint16_t count)
{
	CH(c, AUDIO_ENVELOPE1) = (uint16_t)((CH(c, AUDIO_ENVELOPE1) & ~AUDIO_ENVELOPE_RPCNT_MASK) | ((count << AUDIO_ENVELOPE_RPCNT_SHIFT) & AUDIO_ENVELOPE_RPCNT_MASK));
}
static inline uint16_t env_addr_high(Spg2xx *m, int c) { return CH(c, AUDIO_ENVELOPE_ADDR_HIGH) & AUDIO_EADDR_HIGH_MASK; }
static inline uint16_t env_eaoffset(Spg2xx *m, int c) { return CH(c, AUDIO_ENVELOPE_LOOP_CTRL) & AUDIO_EAOFFSET_MASK; }
static inline uint16_t rampdown_offset(Spg2xx *m, int c) { return (CH(c, AUDIO_ENVELOPE_LOOP_CTRL) & AUDIO_RAMPDOWN_OFFSET_MASK) >> AUDIO_RAMPDOWN_OFFSET_SHIFT; }
static inline uint16_t rampdown_clock(Spg2xx *m, int c) { return PH(c, AUDIO_RAMP_DOWN_CLOCK) & AUDIO_RAMP_DOWN_CLOCK_MASK; }
static inline uint32_t get_phase(Spg2xx *m, int c)
{
	if (m->soc110)
		return CH(c, 0xe);
	return ((uint32_t)(PH(c, AUDIO_PHASE_HIGH) & AUDIO_PHASE_HIGH_MASK) << 16) | PH(c, AUDIO_PHASE);
}
static inline uint32_t wave_addr(Spg2xx *m, int c) { return ((uint32_t)(CH(c, AUDIO_MODE) & AUDIO_WADDR_HIGH_MASK) << 16) | CH(c, AUDIO_WAVE_ADDR); }
static inline uint32_t loop_addr(Spg2xx *m, int c) { return ((uint32_t)((CH(c, AUDIO_MODE) & AUDIO_LADDR_HIGH_MASK) >> AUDIO_LADDR_HIGH_SHIFT) << 16) | CH(c, AUDIO_LOOP_ADDR); }
static inline uint32_t env_addr(Spg2xx *m, int c) { return ((uint32_t)env_addr_high(m, c) << 16) | CH(c, AUDIO_ENVELOPE_ADDR); }
static inline uint16_t vol_sel(Spg2xx *m) { return (A.ctrl_regs[AUDIO_CONTROL] & AUDIO_CONTROL_VOLSEL_MASK) >> AUDIO_CONTROL_VOLSEL_SHIFT; }

static inline void set_wave_addr(Spg2xx *m, int c, uint32_t addr)
{
	CH(c, AUDIO_MODE) &= ~AUDIO_WADDR_HIGH_MASK;
	CH(c, AUDIO_MODE) |= (addr >> 16) & AUDIO_WADDR_HIGH_MASK;
	CH(c, AUDIO_WAVE_ADDR) = addr & 0xffff;
}
static inline void inc_wave_addr(Spg2xx *m, int c) { set_wave_addr(m, c, wave_addr(m, c) + 1); }

/* space_read_callback -> spg24x_device::space_r -> program space read_word */
static inline uint16_t read_space(Spg2xx *m, uint32_t offset) { return spg2xx_read(m, offset & 0x3fffff); }

static const uint32_t s_rampdown_frame_counts[8] = { 13*4, 13*16, 13*64, 13*256, 13*1024, 13*4096, 13*8192, 13*8192 };
static const uint32_t s_envclk_frame_counts[16] = { 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 8192, 8192, 8192, 8192 };

static uint32_t envelope_clock(Spg2xx *m, int c)
{
	if (c < 4) return (A.ctrl_regs[AUDIO_ENVCLK0] >> (c << 2)) & 0x000f;
	if (c < 8) return (A.ctrl_regs[AUDIO_ENVCLK0_HIGH] >> ((c - 4) << 2)) & 0x000f;
	if (c < 12) return (A.ctrl_regs[AUDIO_ENVCLK1] >> ((c - 8) << 2)) & 0x000f;
	return (A.ctrl_regs[AUDIO_ENVCLK1_HIGH] >> ((c - 12) << 2)) & 0x000f;
}
static inline uint32_t rampdown_frame_count(Spg2xx *m, int c) { return s_rampdown_frame_counts[rampdown_clock(m, c)]; }
static inline uint32_t envclk_frame_count(Spg2xx *m, int c) { return s_envclk_frame_counts[envelope_clock(m, c)]; }

/* --------------------------------------------------------- IRQs ------ */

static void check_irqs(Spg2xx *m, uint16_t changed)
{
	if (changed & (AUDIO_BIS_MASK | AUDIO_BIE_MASK)) { /* Beat IRQ -> audioirq_w -> IRQ4 (SPG110: FIQ) */
		const int on = (A.ctrl_regs[AUDIO_BEAT_COUNT] & (AUDIO_BIS_MASK | AUDIO_BIE_MASK)) == (AUDIO_BIS_MASK | AUDIO_BIE_MASK);
		spg_irq(m, m->soc110 ? UNSP_FIQ_LINE : UNSP_IRQ4_LINE, on);
	}
}

void spg_audio_chirq(Spg2xx *m, int channel)
{
	/* irq_tick -> channel_irq_callback -> audiochirq_w -> FIQ */
	if (!((A.ctrl_regs[AUDIO_CHANNEL_FIQ_STATUS] >> channel) & 1)) {
		A.ctrl_regs[AUDIO_CHANNEL_FIQ_STATUS] |= (uint16_t)(1 << channel);
		if (!m->soc110)   /* spg110_device does not bind the channel IRQ callback */
			spg_irq(m, UNSP_FIQ_LINE, 1);
	}
}

/* ------------------------------------------------- channel control --- */

static void start_channel(Spg2xx *m, int c)
{
	if (m->soc110 && c >= 8) {
		/* SPG110: registers 0x3000-0x307f reach channels 0-7 only; the rate of 8-15 stays 0, so
		 * MAME never runs their timer (from_hz(0)); slot 15 serves the video DMA */
	} else if ((A.ctrl_regs[AUDIO_CHANNEL_FIQ_ENABLE] >> c) & 1) {
		const uint64_t p = spg_hz_to_q16(A.channel_rate[c]);
		if (p)
			spg_timer_start(m, SPG_EV_CHIRQ0 + c, p, p);
		else
			spg_timer_stop(m, SPG_EV_CHIRQ0 + c);   /* MAME: attotime::from_hz(0) = never */
	} else {
		spg_timer_stop(m, SPG_EV_CHIRQ0 + c);
	}
	A.ctrl_regs[AUDIO_CHANNEL_STATUS] |= (uint16_t)(1 << c);
	A.envelope_addr[c] = env_addr(m, c);
	set_env_count(m, c, env_load(m, c));
	ima_reset(&A.adpcm[c]);
	A.sample_shift[c] = 0;
	A.sample_count[c] = 0;
	if (adpcm36_bit(m, c))
		memset(&A.adpcm36[c], 0, sizeof(A.adpcm36[c]));
}

static void stop_channel(Spg2xx *m, int c)
{
	A.ctrl_regs[AUDIO_CHANNEL_STATUS] &= ~(1 << c);
	CH(c, AUDIO_MODE) &= ~AUDIO_ADPCM_MASK;
	A.ctrl_regs[AUDIO_CHANNEL_TONE_RELEASE] &= ~(1 << c);
	A.ctrl_regs[AUDIO_ENV_RAMP_DOWN] &= ~(1 << c);
	if (!(m->soc110 && c >= 8))
		spg_timer_stop(m, SPG_EV_CHIRQ0 + c);
}

static void loop_channel(Spg2xx *m, int c)
{
	set_wave_addr(m, c, loop_addr(m, c));
	A.sample_shift[c] = 0;
}

static uint16_t decode_adpcm36_nybble(Spg2xx *m, int c, uint8_t data)
{
	SpgAdpcm36 *state = &A.adpcm36[c];
	const int32_t shift = state->header & 0xf;
	const int16_t filter = (int16_t)((state->header & 0x3f0) >> 4);
	const int16_t f0 = (int16_t)(filter | ((filter & 0x20) ? ~0x3f : 0)); /* sign extend */
	const int32_t f1 = 0;
	int16_t sdata = (int16_t)(data << 12);
	sdata = (int16_t)((sdata >> shift) + (((state->prevsamp[0] * f0) + (state->prevsamp[1] * f1) + 32) >> 12));
	state->prevsamp[1] = state->prevsamp[0];
	state->prevsamp[0] = sdata;
	return (uint16_t)sdata ^ 0x8000;
}

static int fetch_sample(Spg2xx *m, int c, const int s110)
{
	CH(c, AUDIO_WAVE_DATA_PREV) = CH(c, AUDIO_WAVE_DATA);
	const uint16_t tm = tone_mode(m, c);

	if (adpcm36_bit(m, c) && tm != 0 && A.adpcm36[c].remaining == 0) {
		A.adpcm36[c].header = read_space(m, wave_addr(m, c));
		A.adpcm36[c].remaining = 8;
		inc_wave_addr(m, c);
	}

	uint16_t raw_sample = tm ? read_space(m, wave_addr(m, c)) : CH(c, AUDIO_WAVE_DATA);

	if (adpcm_bit(m, c, s110) || adpcm36_bit(m, c)) {
		if (tm != 0 && raw_sample == 0xffff) {
			if (tm == AUDIO_TONE_MODE_HW_ONESHOT) {
				A.sample_count[c] = 0;
				A.ctrl_regs[AUDIO_CHANNEL_STOP] |= (uint16_t)(1 << c);
				stop_channel(m, c);
				return 0;
			}
			A.sample_count[c] = 0;
			loop_channel(m, c);
			CH(c, AUDIO_MODE) &= ~AUDIO_ADPCM_MASK;
		} else {
			CH(c, AUDIO_WAVE_DATA) = raw_sample;
			CH(c, AUDIO_WAVE_DATA) >>= A.sample_shift[c];
			const uint8_t adpcm_sample = (uint8_t)(CH(c, AUDIO_WAVE_DATA) & 0x000f);
			if (adpcm36_bit(m, c))
				CH(c, AUDIO_WAVE_DATA) = decode_adpcm36_nybble(m, c, adpcm_sample);
			else
				CH(c, AUDIO_WAVE_DATA) = (uint16_t)ima_clock(&A.adpcm[c], adpcm_sample) ^ 0x8000;
		}
		A.sample_count[c]++;
	} else if (bit16(m, c, s110)) {
		if (tm != 0 && raw_sample == 0xffff) {
			if (tm == AUDIO_TONE_MODE_HW_ONESHOT) {
				A.sample_count[c] = 0;
				stop_channel(m, c);
				return 0;
			}
			A.sample_count[c] = 0;
			loop_channel(m, c);
		} else {
			CH(c, AUDIO_WAVE_DATA) = raw_sample;
		}
		A.sample_count[c]++;
	} else {
		if (tm != 0) {
			if (A.sample_shift[c])
				raw_sample &= 0xff00;
			else
				raw_sample <<= 8;
			raw_sample |= raw_sample >> 8;
			if (raw_sample == 0xffff) {
				if (tm == AUDIO_TONE_MODE_HW_ONESHOT) {
					A.sample_count[c] = 0;
					A.ctrl_regs[AUDIO_CHANNEL_STOP] |= (uint16_t)(1 << c);
					stop_channel(m, c);
					return 0;
				}
				A.sample_count[c] = 0;
				loop_channel(m, c);
			} else {
				CH(c, AUDIO_WAVE_DATA) = raw_sample;
			}
		}
		A.sample_count[c]++;
	}
	return 1;
}

static int advance_channel(Spg2xx *m, int c, const int s110)
{
	A.channel_rate_accum[c] += A.channel_rate[c];
	uint32_t samples_to_advance = 0;
	while (A.channel_rate_accum[c] >= 70312.5) {
		A.channel_rate_accum[c] -= 70312.5;
		samples_to_advance++;
	}
	if (!samples_to_advance)
		return 1;

	int playing = 1;
	for (uint32_t s = 0; s < samples_to_advance; s++) {
		playing = fetch_sample(m, c, s110);
		if (!playing)
			break;
		if (adpcm_bit(m, c, s110) || adpcm36_bit(m, c)) {
			A.sample_shift[c] += 4;
			if (A.sample_shift[c] >= 16) {
				A.sample_shift[c] = 0;
				inc_wave_addr(m, c);
				if (adpcm36_bit(m, c))
					A.adpcm36[c].remaining--;
			}
		} else if (bit16(m, c, s110)) {
			inc_wave_addr(m, c);
		} else {
			A.sample_shift[c] += 8;
			if (A.sample_shift[c] >= 16) {
				A.sample_shift[c] = 0;
				inc_wave_addr(m, c);
			}
		}
	}
	return playing;
}

static void rampdown_tick(Spg2xx *m, int c)
{
	const uint8_t old_edd = (uint8_t)get_edd(m, c);
	uint8_t new_edd = (uint8_t)(old_edd - rampdown_offset(m, c));
	if (new_edd > old_edd)
		new_edd = 0;
	if (new_edd) {
		CH(c, AUDIO_ENVELOPE_DATA) &= ~AUDIO_EDD_MASK;
		CH(c, AUDIO_ENVELOPE_DATA) |= new_edd & AUDIO_EDD_MASK;
		A.rampdown_frame[c] = rampdown_frame_count(m, c);
	} else {
		A.ctrl_regs[AUDIO_CHANNEL_STOP] |= (uint16_t)(1 << c);
		stop_channel(m, c);
	}
}

static int envelope_tick(Spg2xx *m, int c)
{
	uint16_t new_count = env_count(m, c);
	const uint16_t curr_edd = get_edd(m, c);
	int edd_changed = 0;
	if (new_count > 0) {
		new_count--;
		set_env_count(m, c, new_count);
	}
	if (new_count == 0) {
		const uint16_t target = env_target(m, c);
		uint16_t new_edd = curr_edd;
		const uint16_t inc = env_inc(m, c);
		if (new_edd != target) {
			if (env_sign(m, c)) {
				new_edd -= inc;
				if (new_edd > curr_edd)
					new_edd = 0;
				else if (new_edd < target)
					new_edd = target;
				if (new_edd == 0) {
					A.ctrl_regs[AUDIO_CHANNEL_STOP] |= (uint16_t)(1 << c);
					stop_channel(m, c);
					return 1;
				}
			} else {
				new_edd += inc;
				if (new_edd >= target)
					new_edd = target;
			}
		}
		if (new_edd == target) {
			if (env_repeat_bit(m, c)) {
				const uint16_t repeat_count = (uint16_t)(env_repeat_count(m, c) - 1);
				if (repeat_count == 0) {
					CH(c, AUDIO_ENVELOPE0) = read_space(m, A.envelope_addr[c]);
					CH(c, AUDIO_ENVELOPE1) = read_space(m, A.envelope_addr[c] + 1);
					CH(c, AUDIO_ENVELOPE_LOOP_CTRL) = read_space(m, A.envelope_addr[c] + 2);
					A.envelope_addr[c] = env_addr(m, c) + env_eaoffset(m, c);
				} else {
					set_env_repeat_count(m, c, repeat_count);
				}
			} else {
				CH(c, AUDIO_ENVELOPE0) = read_space(m, A.envelope_addr[c]);
				CH(c, AUDIO_ENVELOPE1) = read_space(m, A.envelope_addr[c] + 1);
				A.envelope_addr[c] += 2;
			}
		}
		new_count = env_load(m, c);
		set_env_count(m, c, new_count);
		set_edd(m, c, (uint8_t)new_edd);
		edd_changed = 1;
	}
	return edd_changed;
}

/* ------------------------------------------------ stream + beat ------ */

static void beat_tick(Spg2xx *m)
{
	/* audio_beat_tick */
	if (A.curr_beat_base_count > 0)
		A.curr_beat_base_count--;
	if (A.curr_beat_base_count == 0) {
		A.curr_beat_base_count = A.ctrl_regs[AUDIO_BEAT_BASE_COUNT];
		uint16_t beat_count = A.ctrl_regs[AUDIO_BEAT_COUNT] & AUDIO_BEAT_COUNT_MASK;
		if (beat_count > 0) {
			beat_count--;
			A.ctrl_regs[AUDIO_BEAT_COUNT] = (uint16_t)((A.ctrl_regs[AUDIO_BEAT_COUNT] & ~AUDIO_BEAT_COUNT_MASK) | beat_count);
		}
		if (beat_count == 0 && (A.ctrl_regs[AUDIO_BEAT_COUNT] & AUDIO_BIE_MASK)) {
			A.ctrl_regs[AUDIO_BEAT_COUNT] |= AUDIO_BIS_MASK;
			check_irqs(m, AUDIO_BIS_MASK);
		}
	}
}

static inline __attribute__((always_inline)) void stream_sample(Spg2xx *m, const int s110)
{
	/* sound_stream_update, one sample */
	int32_t left_total = 0, right_total = 0;
	/* active channels only, in ascending order: processing channel c can only stop c itself,
	 * so this visits exactly the channels the 16-way loop of MAME would */
	for (uint32_t live = A.ctrl_regs[AUDIO_CHANNEL_STATUS] & 0xffff; live; live &= live - 1) {
		const int c = __builtin_ctz(live);
		if (advance_channel(m, c, s110)) {
			int32_t sample = (int16_t)(CH(c, AUDIO_WAVE_DATA) ^ 0x8000);
			if (!(A.ctrl_regs[AUDIO_CONTROL] & AUDIO_CONTROL_NOINT_MASK)) {
				int32_t prev_sample = (int16_t)(CH(c, AUDIO_WAVE_DATA_PREV) ^ 0x8000);
				const int16_t lerp_factor = (int16_t)((A.channel_rate_accum[c] / 70312.5) * 256.0);
				prev_sample = (prev_sample * (0x100 - lerp_factor)) >> 8;
				sample = (sample * lerp_factor) >> 8;
				sample += prev_sample;
			}
			sample = (sample * (int32_t)get_edd(m, c)) >> 7;

			const int32_t vol = get_volume(m, c);
			const int32_t pan = get_pan(m, c);
			int32_t pan_left, pan_right;
			if (pan < 0x40) {
				pan_left = 0x7f * vol;
				pan_right = pan * 2 * vol;
			} else {
				pan_left = (0x7f - pan) * 2 * vol;
				pan_right = 0x7f * vol;
			}
			left_total += ((int16_t)sample * (int16_t)pan_left) >> 14;
			right_total += ((int16_t)sample * (int16_t)pan_right) >> 14;

			const uint16_t mask = (uint16_t)(1 << c);
			if (A.ctrl_regs[AUDIO_ENV_RAMP_DOWN] & mask) {
				if (A.rampdown_frame[c] > 0)
					A.rampdown_frame[c]--;
				if (A.rampdown_frame[c] == 0)
					rampdown_tick(m, c);
			} else if (!(A.ctrl_regs[AUDIO_CHANNEL_ENV_MODE] & mask)) {
				if (A.envclk_frame[c] > 0)
					A.envclk_frame[c]--;
				if (A.envclk_frame[c] == 0) {
					envelope_tick(m, c);
					A.envclk_frame[c] = envclk_frame_count(m, c);
				}
			}
		}
	}

	if (A.ctrl_regs[AUDIO_WAVE_IN_L])
		left_total += (int32_t)(A.ctrl_regs[AUDIO_WAVE_IN_L] - 0x8000);
	if (A.ctrl_regs[AUDIO_WAVE_IN_R])
		right_total += (int32_t)(A.ctrl_regs[AUDIO_WAVE_IN_R] - 0x8000);

	/* SPG110 (VitaPlugTV, not in MAME): the games write 0x000f to the control register (volume select 0,
	 * 1/16 on the SPG24x) and come out ~20 dB below the SPG24x games; MAME's volume select is itself a
	 * guess ("hack it for now"). The SPG110 output uses the 1/4 scale. */
	switch (s110 ? 1 : vol_sel(m)) {
	case 0: left_total >>= 4; right_total >>= 4; break; /* 1/16 */
	case 1: case 2: case 3:                             /* 1/4, 1, 2 ("hack it for now" in MAME) */
		left_total >>= 2; right_total >>= 2; break;
	}

	const int32_t left_final = (int16_t)((left_total * (int16_t)A.ctrl_regs[AUDIO_MAIN_VOLUME]) >> 7);
	const int32_t right_final = (int16_t)((right_total * (int16_t)A.ctrl_regs[AUDIO_MAIN_VOLUME]) >> 7);

	if (m->audio_raw_count < SPG_AUDIO_RAW_MAX) {
		m->audio_raw[m->audio_raw_count * 2 + 0] = (int16_t)left_final;
		m->audio_raw[m->audio_raw_count * 2 + 1] = (int16_t)right_final;
		m->audio_raw_count++;
	}
}

void spg_audio_tick(Spg2xx *m)
{
	if (m->soc110)
		stream_sample(m, 1);
	else
		stream_sample(m, 0);
	beat_tick(m);
}

/* ------------------------------------------------------- reset ------- */

void spg_audio_reset(Spg2xx *m)
{
	ima_compute_tables();
	memset(&A, 0, sizeof(A));
	for (int i = 0; i < 16; i++)
		A.envclk_frame[i] = 0x04040404u; /* MAME: memset(m_envclk_frame, 4, ...) sets every byte */
	A.ctrl_regs[AUDIO_CHANNEL_REPEAT] = 0x3f;
	A.ctrl_regs[AUDIO_CHANNEL_ENV_MODE] = 0x3f;
	/* m_audio_beat->adjust(from_ticks(4, 281250), 0, from_ticks(4, 281250)): 384 CPU cycles */
	spg_timer_start(m, SPG_EV_AUDIO, SPG_Q16(384), SPG_Q16(384));
	for (int i = 0; i < 16; i++)
		spg_timer_stop(m, SPG_EV_CHIRQ0 + i);
}

/* ------------------------------------------------------ registers ---- */

uint16_t spg_audio_r(Spg2xx *m, uint32_t offset) { return A.regs[offset & 0x1ff]; }
uint16_t spg_audio_phase_r(Spg2xx *m, uint32_t offset) { return A.phase_regs[offset & 0x1ff]; }
uint16_t spg_audio_ctrl_r(Spg2xx *m, uint32_t offset) { return A.ctrl_regs[offset & 0x3ff]; }

void spg_audio_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	offset &= 0x1ff;
	if (m->soc110 && (offset & AUDIO_CHAN_OFFSET_MASK) == 0x0e) {   /* spg110_audio_device::audio_w: phase */
		const int c = (offset & 0x00f0) >> 4;
		A.regs[offset] = data;
		A.channel_rate[c] = ((double)get_phase(m, c) * 140625.0 * 2.0) / (double)(1 << 19);
		A.channel_rate_accum[c] = 0.0;
		return;
	}
	switch (offset & AUDIO_CHAN_OFFSET_MASK) {
	case AUDIO_PAN_VOL: A.regs[offset] = data & AUDIO_PAN_VOL_MASK; break;
	case AUDIO_ENVELOPE_DATA: A.regs[offset] = data & AUDIO_ENVELOPE_DATA_MASK; break;
	case AUDIO_ADPCM_SEL: A.regs[offset] = data & AUDIO_ADPCM_SEL_MASK; break;
	default: A.regs[offset] = data; break;
	}
}

void spg_audio_phase_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	offset &= 0x1ff;
	const int c = (offset & 0x01f0) >> 4;
	switch (offset & AUDIO_CHAN_OFFSET_MASK) {
	case AUDIO_PHASE_HIGH:
		A.phase_regs[offset] = data & AUDIO_PHASE_HIGH_MASK;
		A.channel_rate[c] = ((double)get_phase(m, c) * 140625.0 * 2.0) / (double)(1 << 19);
		A.channel_rate_accum[c] = 0.0;
		break;
	case AUDIO_PHASE_ACCUM_HIGH: A.phase_regs[offset] = data & AUDIO_PHASE_ACCUM_HIGH_MASK; break;
	case AUDIO_TARGET_PHASE_HIGH: A.phase_regs[offset] = data & AUDIO_TARGET_PHASE_HIGH_MASK; break;
	case AUDIO_RAMP_DOWN_CLOCK: A.phase_regs[offset] = data & AUDIO_RAMP_DOWN_CLOCK_MASK; break;
	case AUDIO_PHASE:
		A.phase_regs[offset] = data;
		A.channel_rate[c] = ((double)get_phase(m, c) * 140625.0 * 2.0) / (double)(1 << 19);
		A.channel_rate_accum[c] = 0.0;
		break;
	default: A.phase_regs[offset] = data; break;
	}
}

void spg_audio_ctrl_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	offset &= 0x3ff;
	switch (offset) {
	case AUDIO_CHANNEL_ENABLE: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] = data;
		uint16_t changed = old ^ A.ctrl_regs[offset];
		/* SPG110 (VitaPlugTV, not in MAME): writing 1 starts an idle channel even if its enable bit was
		 * already set. The games end every sound as a one-shot that leaves the bit at 1, then write
		 * the bit again for the next sound (Spider-Man, Classic Arcade Pinball): with MAME's edge rule
		 * they only play their first sounds. */
		if (m->soc110)
			changed |= data & (uint16_t)~A.ctrl_regs[AUDIO_CHANNEL_STATUS] & 0x00ff;
		for (int ch = 0; ch < 16; ch++) {
			const uint16_t mask = (uint16_t)(1 << ch);
			if (!(changed & mask))
				continue;
			if (data & mask) {
				if (A.ctrl_regs[AUDIO_CHANNEL_STOP] & mask)
					continue;
				if (!(A.ctrl_regs[AUDIO_CHANNEL_STATUS] & mask))
					start_channel(m, ch);
			} else if (A.ctrl_regs[AUDIO_CHANNEL_STATUS] & mask) {
				stop_channel(m, ch);
			}
		}
		break;
	}
	case AUDIO_MAIN_VOLUME: A.ctrl_regs[offset] = data & AUDIO_MAIN_VOLUME_MASK; break;
	case AUDIO_CHANNEL_FIQ_ENABLE: A.ctrl_regs[offset] = data; break;
	case AUDIO_CHANNEL_FIQ_STATUS:
		A.ctrl_regs[offset] &= ~data;
		if (!A.ctrl_regs[offset])
			spg_irq(m, UNSP_FIQ_LINE, 0);
		break;
	case AUDIO_BEAT_BASE_COUNT:
		A.ctrl_regs[offset] = data & AUDIO_BEAT_BASE_COUNT_MASK;
		A.curr_beat_base_count = A.ctrl_regs[offset];
		break;
	case AUDIO_BEAT_COUNT: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] &= ~(data & AUDIO_BIS_MASK);
		A.ctrl_regs[offset] &= AUDIO_BIS_MASK;
		A.ctrl_regs[offset] |= data & ~AUDIO_BIS_MASK;
		const uint16_t changed = old ^ A.ctrl_regs[offset];
		if (changed & (AUDIO_BIS_MASK | AUDIO_BIE_MASK))
			check_irqs(m, changed & (AUDIO_BIS_MASK | AUDIO_BIE_MASK));
		break;
	}
	case AUDIO_ENVCLK0:
	case AUDIO_ENVCLK1: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] = data;
		const uint16_t changed = old ^ A.ctrl_regs[offset];
		if (!changed)
			break;
		const int channel_offset = offset == AUDIO_ENVCLK0 ? 0 : 8;
		for (int b = 0; b < 4; b++)
			if (changed & (0x0f << (b << 2)))
				A.envclk_frame[b + channel_offset] = envclk_frame_count(m, b + channel_offset);
		break;
	}
	case AUDIO_ENVCLK0_HIGH:
	case AUDIO_ENVCLK1_HIGH: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] = data;
		const uint16_t changed = old ^ A.ctrl_regs[offset];
		if (!changed)
			break;
		const int channel_offset = offset == AUDIO_ENVCLK0_HIGH ? 0 : 8;
		for (int b = 0; b < 4; b++)
			if (changed & (0x0f << (b << 2)))
				/* MAME stores into channel +4 but reads the clock of the low channel (kept as is) */
				A.envclk_frame[b + channel_offset + 4] = envclk_frame_count(m, b + channel_offset);
		break;
	}
	case AUDIO_ENV_RAMP_DOWN: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] = data & A.ctrl_regs[AUDIO_CHANNEL_STATUS];
		const uint16_t changed = old ^ A.ctrl_regs[offset];
		if (!changed)
			break;
		for (int ch = 0; ch < 16; ch++) {
			const uint16_t mask = (uint16_t)(1 << ch);
			if ((changed & mask) && (data & mask))
				A.rampdown_frame[ch] = rampdown_frame_count(m, ch);
		}
		break;
	}
	case AUDIO_CHANNEL_STOP: {
		const uint16_t old = A.ctrl_regs[offset];
		A.ctrl_regs[offset] &= ~data;
		const uint16_t changed = old ^ A.ctrl_regs[offset];
		for (int ch = 0; ch < 16; ch++) {
			const uint16_t mask = (uint16_t)(1 << ch);
			if (!(changed & mask))
				continue;
			if (!(A.ctrl_regs[AUDIO_CHANNEL_ENABLE] & mask))
				continue;
			if (!(A.ctrl_regs[AUDIO_CHANNEL_STATUS] & mask))
				start_channel(m, ch);
		}
		break;
	}
	case AUDIO_CHANNEL_ZERO_CROSS: A.ctrl_regs[offset] = data; break;
	case AUDIO_CONTROL: A.ctrl_regs[offset] = data & AUDIO_CONTROL_MASK; break;
	case AUDIO_COMPRESS_CTRL: A.ctrl_regs[offset] = data; break;
	case AUDIO_CHANNEL_STATUS: break; /* read-only */
	case AUDIO_CHANNEL_REPEAT:
	case AUDIO_CHANNEL_ENV_MODE:
	case AUDIO_CHANNEL_TONE_RELEASE:
	case AUDIO_CHANNEL_PITCH_BEND:
		A.ctrl_regs[offset] = data;
		break;
	case AUDIO_CHANNEL_ENV_IRQ: A.ctrl_regs[offset] &= ~data; break;
	case AUDIO_EQ_CUTOFF10: case AUDIO_EQ_CUTOFF32: case AUDIO_EQ_GAIN10: case AUDIO_EQ_GAIN32:
		A.ctrl_regs[offset] = data & AUDIO_EQ_MASK;
		break;
	default:
		A.ctrl_regs[offset] = data;
		break;
	}
}

/* Lazy audio (VitaPlugTV): the 70312.5 Hz tick does not end CPU slices; ticks are generated
 * when something could observe them (spg2xx.c). The only tick that changes CPU-visible state on
 * its own is a beat reload that raises the beat IRQ: number of ticks until the next one, from now
 * (1 = the next tick), or 0 if none can happen without a register write. */
uint32_t spg_audio_ticks_to_beat_irq(const Spg2xx *m)
{
	if (!(A.ctrl_regs[AUDIO_BEAT_COUNT] & AUDIO_BIE_MASK))
		return 0;
	const uint32_t c = A.curr_beat_base_count;
	const uint32_t base = A.ctrl_regs[AUDIO_BEAT_BASE_COUNT];
	const uint32_t bc = A.ctrl_regs[AUDIO_BEAT_COUNT] & AUDIO_BEAT_COUNT_MASK;
	const uint32_t first = c > 0 ? c : 1;           /* tick of the first reload */
	const uint32_t interval = base > 0 ? base : 1;  /* ticks between reloads */
	/* reload j (1-based) leaves beat_count = max(bc - j, 0): the IRQ comes with reload max(bc, 1) */
	return first + (bc > 1 ? bc - 1 : 0) * interval;
}
