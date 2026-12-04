// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus SPG2xx-series SoC peripheral emulation (I/O)
    Port of MAME src/devices/machine/spg2xx_io.cpp (spg24x_io_device).

    Not ported (no consumer on the JAKKS Game-Key Ready boards, see
    docs/HARDWARE_NOTES.md): SPI bit timing (registers only), SIO transfers,
    "special function" pin logging.

*****************************************************************************/
#include "spg2xx.h"

#include <string.h>

#define BIT(x, n) (((x) >> (n)) & 1)

enum {
	REG_IO_MODE,
	REG_IOA_DATA, REG_IOA_BUFFER, REG_IOA_DIR, REG_IOA_ATTRIB, REG_IOA_MASK,
	REG_IOB_DATA, REG_IOB_BUFFER, REG_IOB_DIR, REG_IOB_ATTRIB, REG_IOB_MASK,
	REG_IOC_DATA, REG_IOC_BUFFER, REG_IOC_DIR, REG_IOC_ATTRIB, REG_IOC_MASK,
	REG_TIMEBASE_SETUP, REG_TIMEBASE_CLEAR,
	REG_TIMERA_DATA, REG_TIMERA_CTRL, REG_TIMERA_ON, REG_TIMERA_IRQCLR,
	REG_TIMERB_DATA, REG_TIMERB_CTRL, REG_TIMERB_ON, REG_TIMERB_IRQCLR,
	REG_VERT_LINE = 0x1c,
	REG_SYSTEM_CTRL = 0x20, REG_INT_CTRL, REG_INT_CLEAR, REG_EXT_MEMORY_CTRL, REG_WATCHDOG_CLEAR,
	REG_ADC_CTRL, REG_ADC_PAD, REG_ADC_DATA,
	REG_SLEEP_MODE, REG_WAKEUP_SOURCE, REG_WAKEUP_TIME,
	REG_NTSC_PAL,
	REG_PRNG1 = 0x2c, REG_PRNG2,
	REG_FIQ_SEL, REG_DATA_SEGMENT,
	REG_UART_CTRL, REG_UART_STATUS, REG_UART_RESET, REG_UART_BAUD1, REG_UART_BAUD2,
	REG_UART_TXBUF, REG_UART_RXBUF, REG_UART_RXFIFO,
	REG_SPI_CTRL = 0x40, REG_SPI_TXSTATUS, REG_SPI_TXDATA, REG_SPI_RXSTATUS, REG_SPI_RXDATA, REG_SPI_MISC,
	REG_SIO_SETUP = 0x50, REG_SIO_STATUS, REG_SIO_ADDRL, REG_SIO_ADDRH, REG_SIO_DATA, REG_SIO_AUTO_TX_NUM,
	REG_I2C_CMD = 0x58, REG_I2C_STATUS, REG_I2C_ACCESS, REG_I2C_ADDR, REG_I2C_SUBADDR,
	REG_I2C_DATA_OUT, REG_I2C_DATA_IN, REG_I2C_MODE,
	REG_REGULATOR_CTRL = 0x60, REG_CLOCK_CTRL, REG_IO_DRIVE_CTRL
};

#define IO               (m->st.io)
#define IO_IRQ_ENABLE    IO.regs[REG_INT_CTRL]
#define IO_IRQ_STATUS    IO.regs[REG_INT_CLEAR]

/* ------------------------------------------------------ irq outputs --- */
/* spg2xx_device::configure_spg_io: timer -> IRQ2, uart/adc -> IRQ3, ext -> IRQ5,
 * hi-freq periodic -> IRQ6, TMB/4Hz/key -> IRQ7.
 * spg110_device::configure_spg_io: timer -> IRQ3, uart/adc -> IRQ4, ext -> IRQ4,
 * hi-freq periodic -> IRQ5, TMB/4Hz/key -> IRQ6. */

static void check_timers_irq(Spg2xx *m)  { spg_irq(m, m->soc110 ? UNSP_IRQ3_LINE : UNSP_IRQ2_LINE, (IO_IRQ_ENABLE & IO_IRQ_STATUS & 0x0c00) != 0); }
static void check_data_irq(Spg2xx *m)    { spg_irq(m, m->soc110 ? UNSP_IRQ4_LINE : UNSP_IRQ3_LINE, (IO_IRQ_ENABLE & IO_IRQ_STATUS & 0x6100) != 0); }
static void check_external_irq(Spg2xx *m){ spg_irq(m, m->soc110 ? UNSP_IRQ4_LINE : UNSP_IRQ5_LINE, (IO_IRQ_ENABLE & IO_IRQ_STATUS & 0x1200) != 0); }
static void check_hifreq_periodic_irq(Spg2xx *m) { spg_irq(m, m->soc110 ? UNSP_IRQ5_LINE : UNSP_IRQ6_LINE, (IO_IRQ_ENABLE & IO_IRQ_STATUS & 0x0070) != 0); }
static void check_tmb_lofreq_key_irq(Spg2xx *m)  { spg_irq(m, m->soc110 ? UNSP_IRQ6_LINE : UNSP_IRQ7_LINE, (IO_IRQ_ENABLE & IO_IRQ_STATUS & 0x008b) != 0); }

static void check_all_irqs(Spg2xx *m, uint16_t changed)
{
	if (changed & 0x0c00) check_timers_irq(m);
	if (changed & 0x6100) check_data_irq(m);
	if (changed & 0x1200) check_external_irq(m);
	if (changed & 0x0070) check_hifreq_periodic_irq(m);
	if (changed & 0x008b) check_tmb_lofreq_key_irq(m);
}

/* --------------------------------------------------------- reset --- */

void spg_io_reset(Spg2xx *m)
{
	memset(&IO, 0, sizeof(IO));
	IO.regs[REG_EXT_MEMORY_CTRL] = 0x0028;
	IO.regs[REG_PRNG1] = 0x1418;
	IO.regs[REG_PRNG2] = 0x1658;
	/* m_4khz_timer->adjust(from_hz(4096), 0, from_hz(4096)) */
	spg_timer_start(m, SPG_EV_SYS4K, spg_hz_to_q16(4096), spg_hz_to_q16(4096));
	/* m_rng_timer: "timer value is arbitrary" (1234 Hz) */
	spg_timer_start(m, SPG_EV_RNG, spg_hz_to_q16(1234), spg_hz_to_q16(1234));
	spg_timer_stop(m, SPG_EV_TMB1);
	spg_timer_stop(m, SPG_EV_TMB2);
	spg_timer_stop(m, SPG_EV_UART_TX);
	spg_timer_stop(m, SPG_EV_UART_RX);
	spg_timer_stop(m, SPG_EV_TIMER_AB);
	spg_timer_stop(m, SPG_EV_TIMER_C);
	spg_timer_stop(m, SPG_EV_WATCHDOG);
	for (int i = 0; i < 4; i++)
		spg_timer_stop(m, SPG_EV_ADC0 + i);
}

/* ----------------------------------------------------------- PRNG --- */

static uint16_t clock_rng(Spg2xx *m, int which)
{
	const uint16_t value = IO.regs[REG_PRNG1 + which];
	IO.regs[REG_PRNG1 + which] = ((value << 1) | (BIT(value, 14) ^ BIT(value, 13))) & 0x7fff;
	return value;
}

/* ----------------------------------------------------------- GPIO --- */

static uint16_t do_special_gpio(Spg2xx *m, uint32_t index, uint16_t mask)
{
	uint16_t data = 0;
	if (index == 0 && (mask & 0xe000)) {
		const uint8_t csel = unsp_get_csb(&m->cpu) & 0x0e;
		data = (uint16_t)((csel << 12) & mask);
	}
	return data;
}

static void do_gpio(Spg2xx *m, uint32_t offset, int write)
{
	const uint32_t index = (offset - 1) / 5;
	const uint16_t buffer = IO.regs[5 * index + 2];
	const uint16_t dir = IO.regs[5 * index + 3];
	const uint16_t attr = IO.regs[5 * index + 4];
	const uint16_t special = IO.regs[5 * index + 5];

	const uint16_t push = dir;
	const uint16_t pull = (uint16_t)~dir;
	uint16_t what = (buffer & (push | pull));
	what ^= (dir & ~attr);
	what &= ~special;

	if (write && m->hooks.port_out)
		m->hooks.port_out(m->hooks.user, (int)index, what, push & ~special);
	what = (what & ~pull);
	if (!write && m->hooks.port_in)
		what |= m->hooks.port_in(m->hooks.user, (int)index, pull & ~special) & pull;

	what |= do_special_gpio(m, index, special);
	IO.regs[5 * index + 1] = what;
}

/* --------------------------------------------------------- timers --- */

static void increment_timer_a(Spg2xx *m)
{
	IO.regs[REG_TIMERA_DATA]++;
	if (IO.regs[REG_TIMERA_DATA] == 0) {
		IO.regs[REG_TIMERA_DATA] = IO.timer_a_preload;
		const uint16_t old = IO_IRQ_STATUS;
		IO_IRQ_STATUS |= 0x0800;
		const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (changed)
			check_timers_irq(m);
	}
}

static void update_timer_b_rate(Spg2xx *m)
{
	switch (IO.regs[REG_TIMERB_CTRL] & 7) {
	case 2: spg_timer_start(m, SPG_EV_TIMER_C, spg_hz_to_q16(32768), spg_hz_to_q16(32768)); break;
	case 3: spg_timer_start(m, SPG_EV_TIMER_C, spg_hz_to_q16(8192), spg_hz_to_q16(8192)); break;
	case 4: spg_timer_start(m, SPG_EV_TIMER_C, spg_hz_to_q16(4096), spg_hz_to_q16(4096)); break;
	default: spg_timer_stop(m, SPG_EV_TIMER_C); break;
	}
}

static void uart_rx_schedule(Spg2xx *m)
{
	if (!m->st.timers[SPG_EV_UART_RX].active && IO.uart_baud_rate)
		spg_timer_start(m, SPG_EV_UART_RX, spg_hz_to_q16((double)IO.uart_baud_rate / (BIT(IO.regs[REG_UART_CTRL], 5) ? 11 : 10)), 0);
}

void spg_io_event(Spg2xx *m, int ev)
{
	switch (ev) {
	case SPG_EV_SYS4K: {   /* system_timer_tick */
		IO_IRQ_STATUS |= 0x0040;
		int check_lofreq = 0;
		if (++IO.div2k == 2) {
			IO.div2k = 0;
			IO_IRQ_STATUS |= 0x0020;
			if (++IO.div1k == 2) {
				IO.div1k = 0;
				IO_IRQ_STATUS |= 0x0010;
				if (++IO.div4hz == 256) {
					IO.div4hz = 0;
					IO_IRQ_STATUS |= 0x0008;
					check_lofreq = BIT(IO_IRQ_ENABLE, 3);
				}
			}
		}
		check_hifreq_periodic_irq(m);
		if (check_lofreq)
			check_tmb_lofreq_key_irq(m);
		break;
	}
	case SPG_EV_TMB1:
	case SPG_EV_TMB2: {    /* tmb_timer_tick<Which> */
		const int which = ev - SPG_EV_TMB1;
		const uint16_t old = IO_IRQ_STATUS;
		IO_IRQ_STATUS |= (uint16_t)(1 << which);
		const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (changed)
			check_tmb_lofreq_key_irq(m);
		break;
	}
	case SPG_EV_TIMER_AB:  /* timer_ab_tick */
		if (IO.timer_b_tick_rate == 0)
			break;
		if (++IO.timer_b_divisor >= IO.timer_b_tick_rate) {
			IO.timer_b_divisor = 0;
			increment_timer_a(m);
		}
		break;
	case SPG_EV_TIMER_C:   /* timer_c_tick */
		IO.regs[REG_TIMERB_DATA]++;
		if (IO.regs[REG_TIMERB_DATA] == 0) {
			IO.regs[REG_TIMERB_DATA] = IO.timer_b_preload;
			const uint16_t old = IO_IRQ_STATUS;
			IO_IRQ_STATUS |= 0x0400;
			const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
			if (changed)
				check_timers_irq(m);
		}
		break;
	case SPG_EV_RNG:
		clock_rng(m, 0);
		clock_rng(m, 1);
		break;
	case SPG_EV_WATCHDOG:  /* watchdog_tick: pulse the CPU reset line */
		unsp_reset(&m->cpu);
		m->st.fiq_vector = 0xff;
		break;
	case SPG_EV_UART_TX:   /* uart_transmit_tick (no device attached: the byte is dropped) */
		IO.regs[REG_UART_STATUS] |= 0x0002;
		IO.regs[REG_UART_STATUS] &= ~0x0040;
		if (BIT(IO.regs[REG_UART_CTRL], 1)) {
			const uint16_t old = IO_IRQ_STATUS;
			IO_IRQ_STATUS |= 0x0100;
			IO.uart_tx_irq = 1;
			if (IO_IRQ_STATUS != old && BIT(IO_IRQ_ENABLE, 8))
				check_data_irq(m);
		}
		break;
	case SPG_EV_UART_RX:   /* uart_receive_tick */
		IO.regs[REG_UART_STATUS] |= 0x81;
		IO.uart_rx_available = 1;
		if (BIT(IO.regs[REG_UART_CTRL], 0)) {
			IO.uart_rx_irq = 1;
			IO_IRQ_STATUS |= 0x0100;
			if (BIT(IO_IRQ_ENABLE, 8))
				check_data_irq(m);
		}
		break;
	case SPG_EV_ADC0: case SPG_EV_ADC1: case SPG_EV_ADC2: case SPG_EV_ADC3: { /* adc_convert_tick<Which> */
		const int which = ev - SPG_EV_ADC0;
		const uint16_t v = m->hooks.adc_in ? m->hooks.adc_in(m->hooks.user, which) : 0x0fff;
		IO.regs[REG_ADC_DATA] = (v & 0x0fff) | 0x8000;
		IO.regs[REG_ADC_CTRL] |= 0x2000;
		if (BIT(IO.regs[REG_ADC_CTRL], 9)) {
			IO_IRQ_STATUS |= 0x2000;
			if (BIT(IO_IRQ_ENABLE, 13))
				check_data_irq(m);
		}
		break;
	}
	default:
		break;
	}
}

/* ----------------------------------------------------------- read --- */

static uint16_t io_extended_r(Spg2xx *m, uint32_t offset)
{
	uint16_t val = IO.regs[offset];
	switch (offset) {
	case REG_UART_RXBUF:
		if (IO.uart_rx_available) {
			IO.regs[REG_UART_STATUS] &= ~0x0081;
			if (IO.uart_rx_fifo_count) {
				IO.regs[REG_UART_RXBUF] = IO.uart_rx_fifo[IO.uart_rx_fifo_start];
				val = IO.regs[REG_UART_RXBUF];
				IO.uart_rx_fifo_start = (IO.uart_rx_fifo_start + 1) % 8;
				IO.uart_rx_fifo_count--;
				if (IO.uart_rx_fifo_count == 0)
					IO.uart_rx_available = 0;
				else
					uart_rx_schedule(m);
			} else {
				IO.uart_rx_available = 0;
			}
		} else {
			IO.regs[REG_UART_RXFIFO] |= 0x2000;
		}
		break;
	case REG_UART_RXFIFO:
		val &= ~0x0070;
		val |= (IO.uart_rx_available ? 7 : 0) << 4;
		break;
	case REG_SIO_DATA:
		if ((IO.regs[REG_SIO_STATUS] & 0x8000) && !IO.sio_writing) {
			if (--IO.sio_bits_remaining == 0)
				IO.regs[REG_SIO_STATUS] &= ~0x8000;
		}
		break;
	default:
		break;
	}
	return val;
}

uint16_t spg_io_r(Spg2xx *m, uint32_t offset)
{
	if (offset >= 0x30)
		return io_extended_r(m, offset);
	uint16_t val = IO.regs[offset];
	switch (offset) {
	case REG_IOA_DATA: case REG_IOB_DATA: case REG_IOC_DATA:
		do_gpio(m, offset, 0);
		val = IO.regs[offset];
		break;
	case REG_VERT_LINE:
		val = (uint16_t)spg_vpos(m);
		break;
	case REG_NTSC_PAL:
		val = m->st.pal_flag;
		break;
	case REG_PRNG1:
		return clock_rng(m, 0);
	case REG_PRNG2:
		return clock_rng(m, 1);
	case REG_DATA_SEGMENT:
		val = unsp_get_ds(&m->cpu);
		break;
	default:
		break;
	}
	return val;
}

/* ---------------------------------------------------------- write --- */

static void do_i2c(Spg2xx *m)
{
	const uint16_t addr = (uint16_t)(((IO.regs[REG_I2C_ADDR] & 0x06) << 7) | (uint8_t)IO.regs[REG_I2C_SUBADDR]);
	if (IO.regs[REG_I2C_CMD] & 0x40) /* Serial EEPROM read */
		IO.regs[REG_I2C_DATA_IN] = m->hooks.i2c_r ? m->hooks.i2c_r(m->hooks.user, addr) : 0;
	else if (m->hooks.i2c_w)
		m->hooks.i2c_w(m->hooks.user, addr, (uint8_t)IO.regs[REG_I2C_DATA_OUT]);
	IO.regs[REG_I2C_STATUS] |= 1;
}

static void io_extended_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	switch (offset) {
	case REG_UART_CTRL: {
		const uint16_t changed = IO.regs[REG_UART_CTRL] ^ data;
		IO.regs[REG_UART_CTRL] = data;
		if (!BIT(data, 6)) {
			IO.uart_rx_available = 0;
			IO.regs[REG_UART_RXBUF] = 0;
		}
		if (BIT(changed, 7)) {
			if (BIT(data, 7)) {
				IO.regs[REG_UART_STATUS] |= 0x0002;
			} else {
				IO.regs[REG_UART_STATUS] &= ~0x0042;
				spg_timer_stop(m, SPG_EV_UART_TX);
			}
		}
		break;
	}
	case REG_UART_STATUS:
		if (BIT(data, 0)) { IO.regs[REG_UART_STATUS] &= ~1; IO.uart_rx_irq = 0; }
		if (BIT(data, 1)) { IO.regs[REG_UART_STATUS] &= ~2; IO.uart_tx_irq = 0; }
		if (!IO.uart_rx_irq && !IO.uart_tx_irq) {
			const uint16_t old = IO_IRQ_STATUS;
			IO_IRQ_STATUS &= ~0x0100;
			const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
			if (changed)
				check_data_irq(m);
		}
		break;
	case REG_UART_BAUD1:
	case REG_UART_BAUD2: {
		IO.regs[offset] = data;
		const uint32_t divisor = 16 * (0x10000 - ((IO.regs[REG_UART_BAUD2] << 8) | IO.regs[REG_UART_BAUD1]));
		IO.uart_baud_rate = divisor ? SPG_CLOCK / divisor : 0;
		break;
	}
	case REG_UART_TXBUF:
		IO.regs[REG_UART_TXBUF] = data;
		if (BIT(IO.regs[REG_UART_CTRL], 7) && IO.uart_baud_rate) {
			spg_timer_start(m, SPG_EV_UART_TX, spg_hz_to_q16((double)IO.uart_baud_rate / (BIT(IO.regs[REG_UART_CTRL], 5) ? 11 : 10)), 0);
			IO.regs[REG_UART_STATUS] &= ~0x0002;
			IO.regs[REG_UART_STATUS] |= 0x0040;
		}
		break;
	case REG_UART_RXBUF:
		break;
	case REG_UART_RXFIFO:
		if (data & 0x8000) {
			IO.uart_rx_available = 0;
			IO.regs[REG_UART_RXBUF] = 0;
		}
		IO.regs[REG_UART_RXFIFO] &= ~data & 0x6000;
		IO.regs[REG_UART_RXFIFO] &= ~0x0007;
		IO.regs[REG_UART_RXFIFO] |= data & 0x0007;
		break;
	case REG_SPI_TXSTATUS:
	case REG_SPI_RXSTATUS:
		/* TODO/UNKNOWN for GKR: SPI unused, register bookkeeping only */
		IO.regs[offset] &= ~0x40f0;
		IO.regs[offset] |= data & 0x40f0;
		if (offset == REG_SPI_RXSTATUS)
			IO.regs[offset] &= ~0x0100;
		if (BIT(data, 15))
			IO.regs[offset] &= ~0x8000;
		break;
	case REG_SPI_RXDATA:
		break;
	case REG_SPI_MISC:
		IO.regs[offset] &= ~0x0300;
		IO.regs[offset] |= data & 0x0300;
		break;
	case REG_SIO_SETUP:
		IO.regs[offset] = data;   /* (MAME logs only; the status bits below are its side effects) */
		if (BIT(data, 10)) {
			IO.regs[REG_SIO_STATUS] |= 0x8000;
			IO.sio_bits_remaining = BIT(data, 7) ? 16 : 8;
			IO.sio_writing = BIT(data, 5);
		} else {
			IO.regs[REG_SIO_STATUS] &= ~0x8000;
		}
		break;
	case REG_SIO_DATA:
		if ((IO.regs[REG_SIO_SETUP] & 0x8000) && IO.sio_writing) {
			if (--IO.sio_bits_remaining == 0)
				IO.regs[REG_SIO_STATUS] &= ~0x8000;
		}
		break;
	case REG_I2C_CMD:
		IO.regs[REG_I2C_CMD] = data;
		do_i2c(m);
		break;
	case REG_I2C_STATUS:
		IO.regs[REG_I2C_STATUS] &= ~data;
		break;
	default:
		IO.regs[offset] = data;
		break;
	}
}

void spg_io_w(Spg2xx *m, uint32_t offset, uint16_t data)
{
	if (offset >= 0x30) {
		io_extended_w(m, offset, data);
		return;
	}
	switch (offset) {
	case REG_IO_MODE:
		IO.regs[REG_IO_MODE] = data;
		break;
	case REG_IOA_DATA: case REG_IOB_DATA: case REG_IOC_DATA:
		offset++; /* data register writes go to the buffer register */
		/* fall through */
	case REG_IOA_BUFFER: case REG_IOA_ATTRIB:
	case REG_IOB_BUFFER: case REG_IOB_ATTRIB:
	case REG_IOC_BUFFER: case REG_IOC_DIR: case REG_IOC_ATTRIB: case REG_IOC_MASK:
	case REG_IOA_DIR: case REG_IOB_DIR:
		IO.regs[offset] = data;
		do_gpio(m, offset, 1);
		break;
	case REG_IOA_MASK:
	case REG_IOB_MASK:
		IO.regs[offset] = data;
		break;
	case REG_TIMEBASE_SETUP: {
		static const uint32_t s_tmb1_freq[2][4] = { { 8, 16, 32, 64 }, { 12000, 24000, 40000, 40000 } };
		static const uint32_t s_tmb2_freq[2][4] = { { 128, 256, 512, 1024 }, { 105000, 210000, 420000, 840000 } };
		IO.regs[REG_TIMEBASE_SETUP] = data;
		const uint8_t hifreq = BIT(data, 4);
		const uint32_t f1 = s_tmb1_freq[hifreq][data & 3];
		const uint32_t f2 = s_tmb2_freq[hifreq][(data >> 2) & 3];
		spg_timer_start(m, SPG_EV_TMB1, spg_hz_to_q16(f1), spg_hz_to_q16(f1));
		spg_timer_start(m, SPG_EV_TMB2, spg_hz_to_q16(f2), spg_hz_to_q16(f2));
		break;
	}
	case REG_TIMEBASE_CLEAR:
		IO.div2k = 0;
		IO.div1k = 0;
		IO.div4hz = 0;
		break;
	case REG_TIMERA_DATA:
		IO.regs[REG_TIMERA_DATA] = data;
		IO.timer_a_preload = data;
		break;
	case REG_TIMERA_CTRL: {
		IO.regs[REG_TIMERA_CTRL] = data;
		int timer_a_rate = 0;
		switch (data & 7) {
		case 2: timer_a_rate = 32768; break;
		case 3: timer_a_rate = 8192; break;
		case 4: timer_a_rate = 4096; break;
		default: break;
		}
		if (timer_a_rate)
			spg_timer_start(m, SPG_EV_TIMER_AB, spg_hz_to_q16(timer_a_rate), spg_hz_to_q16(timer_a_rate));
		else
			spg_timer_stop(m, SPG_EV_TIMER_AB);
		switch ((data >> 3) & 7) {
		case 0: IO.timer_b_tick_rate = (uint16_t)(timer_a_rate / 2048); break;
		case 1: IO.timer_b_tick_rate = (uint16_t)(timer_a_rate / 1024); break;
		case 2: IO.timer_b_tick_rate = (uint16_t)(timer_a_rate / 256); break;
		case 3: IO.timer_b_tick_rate = 0; break;
		case 4: IO.timer_b_tick_rate = (uint16_t)(timer_a_rate / 4); break;
		case 5: IO.timer_b_tick_rate = (uint16_t)(timer_a_rate / 2); break;
		case 6: IO.timer_b_tick_rate = 1; break;
		case 7: IO.timer_b_tick_rate = 0; break;
		}
		break;
	}
	case REG_TIMERA_IRQCLR: {
		const uint16_t old = IO_IRQ_STATUS;
		IO_IRQ_STATUS &= ~0x0800;
		const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (changed)
			check_timers_irq(m);
		break;
	}
	case REG_TIMERB_DATA:
		IO.regs[REG_TIMERB_DATA] = data;
		IO.timer_b_preload = data;
		break;
	case REG_TIMERB_CTRL:
		IO.regs[REG_TIMERB_CTRL] = data;
		if (IO.regs[REG_TIMERB_ON] == 1)
			update_timer_b_rate(m);
		break;
	case REG_TIMERB_ON:
		IO.regs[REG_TIMERB_ON] = data & 1;
		if (data & 1)
			update_timer_b_rate(m);
		else
			spg_timer_stop(m, SPG_EV_TIMER_C);
		break;
	case REG_TIMERB_IRQCLR: {
		const uint16_t old = IO_IRQ_STATUS;
		IO_IRQ_STATUS &= ~0x0400;
		const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (changed)
			check_timers_irq(m);
		break;
	}
	case REG_SYSTEM_CTRL: {
		const uint16_t old = IO.regs[REG_SYSTEM_CTRL];
		IO.regs[REG_SYSTEM_CTRL] = data;
		if (BIT(old, 15) != BIT(data, 15)) {
			if (BIT(data, 15))
				spg_timer_start(m, SPG_EV_WATCHDOG, SPG_Q16(SPG_CLOCK / 4 * 3), 0); /* 750 ms */
			else
				spg_timer_stop(m, SPG_EV_WATCHDOG);
		}
		break;
	}
	case REG_INT_CTRL: {
		const uint16_t old = IO_IRQ_ENABLE;
		IO.regs[REG_INT_CTRL] = data;
		const uint16_t changed = (IO_IRQ_STATUS & old) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (changed)
			check_all_irqs(m, changed);
		break;
	}
	case REG_INT_CLEAR: {
		const uint16_t old = IO_IRQ_STATUS;
		IO_IRQ_STATUS &= ~data;
		const uint16_t changed = (old & IO_IRQ_ENABLE) ^ (IO_IRQ_STATUS & IO_IRQ_ENABLE);
		if (IO.uart_rx_irq || IO.uart_tx_irq)
			IO_IRQ_STATUS |= 0x0100;
		if (changed)
			check_all_irqs(m, changed);
		break;
	}
	case REG_EXT_MEMORY_CTRL:
		/* chip select callback: unused by the GKR boards */
		IO.regs[REG_EXT_MEMORY_CTRL] = data;
		break;
	case REG_WATCHDOG_CLEAR:
		if (data == 0x55aa && BIT(IO.regs[REG_SYSTEM_CTRL], 15))
			spg_timer_start(m, SPG_EV_WATCHDOG, SPG_Q16(SPG_CLOCK / 4 * 3), 0);
		break;
	case REG_ADC_CTRL: {
		const uint16_t old_ctrl = IO.regs[REG_ADC_CTRL];
		IO.regs[REG_ADC_CTRL] = data & ~0x2000;
		if (BIT(old_ctrl, 13) && BIT(data, 13)) {
			IO.regs[REG_ADC_CTRL] &= ~0x2000;
			IO_IRQ_STATUS &= ~0x2000;
			check_data_irq(m);
		}
		if (BIT(IO.regs[REG_ADC_CTRL], 0)) {
			IO.regs[REG_ADC_CTRL] |= 0x2000;
			const uint16_t ch = (IO.regs[REG_ADC_CTRL] >> 4) & 3;
			if (!BIT(old_ctrl, 12) && BIT(IO.regs[REG_ADC_CTRL], 12)) {
				IO.regs[REG_ADC_CTRL] &= ~0x3000;
				const uint32_t adc_clocks = 16u << ((IO.regs[REG_ADC_CTRL] >> 2) & 3);
				spg_timer_start(m, SPG_EV_ADC0 + ch, SPG_Q16(adc_clocks), 0);
				IO.regs[REG_ADC_DATA] &= ~0x8000;
			}
			if (BIT(data, 10)) {
				IO.regs[REG_ADC_DATA] &= ~0x8000;
				spg_timer_start(m, SPG_EV_ADC0 + ch, spg_hz_to_q16(8000), spg_hz_to_q16(8000));
			}
		} else {
			for (int i = 0; i < 4; i++)
				spg_timer_stop(m, SPG_EV_ADC0 + i);
		}
		break;
	}
	case REG_ADC_PAD:
		IO.regs[REG_ADC_PAD] = data;
		for (int i = 0; i < 4; i++)
			if (!BIT(data, i))
				spg_timer_stop(m, SPG_EV_ADC0 + i);
		break;
	case REG_PRNG1:
		IO.regs[REG_PRNG1] = data & 0x7fff;
		break;
	case REG_PRNG2:
		IO.regs[REG_PRNG2] = data & 0x7fff;
		break;
	case REG_FIQ_SEL:
		IO.regs[REG_FIQ_SEL] = data;
		m->st.fiq_vector = data & 7;   /* m_fiq_vector_w(data & 7) */
		break;
	case REG_DATA_SEGMENT:
		unsp_set_ds(&m->cpu, data & 0x3f);
		break;
	default:
		IO.regs[offset] = data;
		break;
	}
}
