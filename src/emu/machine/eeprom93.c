// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*  Serial (Microwire) EEPROM 93Cxx - see eeprom93.h. Port of MAME eepromser.cpp / eeprom.cpp. */
#include "eeprom93.h"

#include <string.h>

enum { ST_IN_RESET, ST_WAIT_FOR_START_BIT, ST_WAIT_FOR_COMMAND, ST_READING_DATA, ST_WAIT_FOR_DATA,
       ST_WAIT_FOR_COMPLETION };
enum { CMD_INVALID, CMD_READ, CMD_WRITE, CMD_ERASE, CMD_LOCK, CMD_UNLOCK, CMD_WRITEALL, CMD_ERASEALL };
enum { EV_CS_RISING, EV_CS_FALLING, EV_CLK_RISING, EV_CLK_FALLING };
enum { T_WRITE, T_WRITE_ALL, T_ERASE, T_ERASE_ALL };

static int ready(const Eeprom93 *e, uint64_t now) { return now >= e->completion_time; }
static int cells(const Eeprom93 *e) { return 1 << e->address_bits; }

static uint32_t internal_read(const Eeprom93 *e, int a)
{
	return (uint32_t)e->data[a * 2] | ((uint32_t)e->data[a * 2 + 1] << 8);
}

static void internal_write(Eeprom93 *e, int a, uint32_t d)
{
	const uint8_t lo = (uint8_t)d, hi = (uint8_t)(d >> 8);
	if (e->data[a * 2] != lo || e->data[a * 2 + 1] != hi)
		e->dirty = 1;
	e->data[a * 2] = lo;
	e->data[a * 2 + 1] = hi;
}

void eeprom93_init_93c66(Eeprom93 *e, uint32_t clock_hz)
{
	memset(e, 0, sizeof(*e));
	e->address_bits = 8;   /* DEFINE_SERIAL_EEPROM_DEVICE(93cxx, 93c66, 93C66, 16, 256, 8) */
	e->data_bytes = 2 << e->address_bits;
	memset(e->data, 0xff, (size_t)e->data_bytes);
	/* eeprom_base_device: write 1750 us, write all 8000 us, erase 1000 us, erase all 8000 us */
	const uint64_t q = (uint64_t)clock_hz << 16;
	e->op_time[T_WRITE] = q * 1750 / 1000000;
	e->op_time[T_WRITE_ALL] = q * 8000 / 1000000;
	e->op_time[T_ERASE] = q * 1000 / 1000000;
	e->op_time[T_ERASE_ALL] = q * 8000 / 1000000;
	e->state = ST_IN_RESET;
	e->locked = 1;
}

uint32_t eeprom93_size(const Eeprom93 *e) { return (uint32_t)e->data_bytes; }

static void parse_command_and_address(Eeprom93 *e)
{
	const int bits = e->address_bits;   /* m_command_address_bits = m_address_bits */
	e->command = CMD_INVALID;
	e->address = e->command_address_accum & ((1 << bits) - 1);
	switch (e->command_address_accum >> bits) {
	case 0:
		switch (e->address >> (bits - 2)) {
		case 0: e->command = CMD_LOCK; break;
		case 1: e->command = CMD_WRITEALL; break;
		case 2: e->command = CMD_ERASEALL; break;
		case 3: e->command = CMD_UNLOCK; break;
		}
		e->address = 0;
		break;
	case 1: e->command = CMD_WRITE; break;
	case 2: e->command = CMD_READ; break;
	case 3: e->command = CMD_ERASE; break;
	}
}

static void execute_command(Eeprom93 *e, uint64_t now)
{
	parse_command_and_address(e);
	e->bits_accum = 0;
	switch (e->command) {
	case CMD_READ:
		e->shift_register = 0;
		e->state = ST_READING_DATA;
		break;
	case CMD_WRITE:
	case CMD_WRITEALL:
		e->shift_register = 0;
		e->state = ST_WAIT_FOR_DATA;
		break;
	case CMD_ERASE:
		if (e->locked) { e->state = ST_IN_RESET; break; }
		internal_write(e, e->address & (cells(e) - 1), 0xffff);
		e->completion_time = now + e->op_time[T_ERASE];
		e->state = ST_WAIT_FOR_COMPLETION;
		break;
	case CMD_LOCK:
		e->locked = 1;
		e->state = ST_IN_RESET;
		break;
	case CMD_UNLOCK:
		e->locked = 0;
		e->state = ST_IN_RESET;
		break;
	case CMD_ERASEALL:
		if (e->locked) { e->state = ST_IN_RESET; break; }
		for (int a = 0; a < cells(e); a++)
			internal_write(e, a, 0xffff);
		e->completion_time = now + e->op_time[T_ERASE_ALL];
		e->state = ST_WAIT_FOR_COMPLETION;
		break;
	default:   /* MAME: fatal error (cannot happen: every opcode decodes) */
		e->state = ST_IN_RESET;
		break;
	}
}

static void execute_write_command(Eeprom93 *e, uint64_t now)
{
	if (e->locked) {
		e->state = ST_IN_RESET;
		return;
	}
	if (e->command == CMD_WRITE) {
		internal_write(e, e->address & (cells(e) - 1), e->shift_register & 0xffff);
		e->completion_time = now + e->op_time[T_WRITE];
	} else {   /* WRITEALL: ANDs against the present data (ERASEALL is required before) */
		for (int a = 0; a < cells(e); a++)
			internal_write(e, a, internal_read(e, a) & e->shift_register & 0xffff);
		e->completion_time = now + e->op_time[T_WRITE_ALL];
	}
	e->state = ST_WAIT_FOR_COMPLETION;
}

static void handle_event(Eeprom93 *e, int ev, uint64_t now)
{
	switch (e->state) {
	case ST_IN_RESET:
		if (ev == EV_CS_RISING)
			e->state = ST_WAIT_FOR_START_BIT;
		break;
	case ST_WAIT_FOR_START_BIT:
		/* a CLK edge at the same time as the CS rising edge is ignored */
		if (ev == EV_CLK_RISING && e->di && ready(e, now) && now > e->last_cs_rising_edge_time) {
			e->command_address_accum = e->bits_accum = 0;
			e->state = ST_WAIT_FOR_COMMAND;
		} else if (ev == EV_CS_FALLING)
			e->state = ST_IN_RESET;
		break;
	case ST_WAIT_FOR_COMMAND:
		if (ev == EV_CLK_RISING) {
			e->command_address_accum = (e->command_address_accum << 1) | e->di;
			if (++e->bits_accum == 2 + e->address_bits)
				execute_command(e, now);
		} else if (ev == EV_CS_FALLING)
			e->state = ST_IN_RESET;
		break;
	case ST_READING_DATA:
		if (ev == EV_CLK_RISING) {
			const int bit_index = e->bits_accum++;
			/* streaming: the address wraps on multi-word reads */
			if (bit_index % 16 == 0)
				e->shift_register = internal_read(e, (e->address + e->bits_accum / 16) & (cells(e) - 1)) << 16;
			else
				e->shift_register = (e->shift_register << 1) | 1;
		} else if (ev == EV_CS_FALLING)
			e->state = ST_IN_RESET;
		break;
	case ST_WAIT_FOR_DATA:
		if (ev == EV_CLK_RISING) {
			e->shift_register = (e->shift_register << 1) | (uint32_t)e->di;
			if (++e->bits_accum == 16)
				execute_write_command(e, now);
		} else if (ev == EV_CS_FALLING)
			e->state = ST_IN_RESET;
		break;
	case ST_WAIT_FOR_COMPLETION:
		if (ev == EV_CS_FALLING)
			e->state = ST_IN_RESET;
		break;
	}
}

void eeprom93_cs_write(Eeprom93 *e, int state, uint64_t now)
{
	state &= 1;
	if (state == e->cs)
		return;
	e->cs = state;
	if (state)
		e->last_cs_rising_edge_time = now;
	handle_event(e, state ? EV_CS_RISING : EV_CS_FALLING, now);
}

void eeprom93_clk_write(Eeprom93 *e, int state, uint64_t now)
{
	state &= 1;
	if (state == e->clk)
		return;
	e->clk = state;
	handle_event(e, state ? EV_CLK_RISING : EV_CLK_FALLING, now);
}

void eeprom93_di_write(Eeprom93 *e, int state) { e->di = state & 1; }

int eeprom93_do_read(const Eeprom93 *e, uint64_t now)
{
	if (e->state == ST_WAIT_FOR_START_BIT)   /* DO is READY/BUSY */
		return ready(e, now);
	if (e->state == ST_READING_DATA)
		return (e->shift_register >> 31) & 1;
	return 1;   /* tristated, pulled up */
}
