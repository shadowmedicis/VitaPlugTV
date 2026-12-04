/* 93C66 serial EEPROM: unlock, write, busy polling, streaming read and lock through a
 * bit-banged Microwire master, as the Hasbro boards drive it through GPIO port A.
 * Part of VitaPlugTV, GPL-3.0-or-later. */
#include "../../src/emu/machine/eeprom93.h"

#include <stdio.h>

static Eeprom93 e;
static uint64_t now = 1;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void tick(void) { now += 100 << 16; }   /* 100 CPU cycles between port writes */
static void cs(int v) { eeprom93_cs_write(&e, v, now); tick(); }
static void clk_bit(int di) { eeprom93_di_write(&e, di); eeprom93_clk_write(&e, 1, now); tick(); eeprom93_clk_write(&e, 0, now); tick(); }
static void command(int op, int addr)   /* start bit, 2-bit opcode, 8-bit address */
{
	cs(1);
	clk_bit(1);
	for (int b = 1; b >= 0; b--) clk_bit((op >> b) & 1);
	for (int b = 7; b >= 0; b--) clk_bit((addr >> b) & 1);
}
static unsigned read_bits(int n)
{
	unsigned v = 0;
	for (int i = 0; i < n; i++) {
		eeprom93_clk_write(&e, 1, now); tick();
		v = (v << 1) | (unsigned)eeprom93_do_read(&e, now);
		eeprom93_clk_write(&e, 0, now); tick();
	}
	return v;
}
static void write_word(int addr, unsigned w)
{
	command(1, addr);
	for (int b = 15; b >= 0; b--) clk_bit((w >> b) & 1);
	cs(0);
}

int main(void)
{
	eeprom93_init_93c66(&e, 27000000);
	CHECK(eeprom93_size(&e) == 512, "size %u", eeprom93_size(&e));

	write_word(5, 0x1234);   /* locked after power on: ignored */
	command(2, 5);
	CHECK(read_bits(16) == 0xffff, "locked write ignored");
	cs(0);

	command(0, 0xc0);   /* EWEN */
	cs(0);
	write_word(5, 0x1234);
	CHECK(e.dirty, "write marks the contents dirty");
	cs(1);   /* busy polling: DO low until the 1.75 ms write cycle ends */
	CHECK(eeprom93_do_read(&e, now) == 0, "busy right after the write");
	now += (uint64_t)47250 << 16;
	CHECK(eeprom93_do_read(&e, now) == 1, "ready after 1.75 ms");
	cs(0);
	write_word(6, 0xbeef);
	now += (uint64_t)47250 << 16;

	command(2, 5);   /* streaming read: 5 then 6 */
	const unsigned w5 = read_bits(16), w6 = read_bits(16);
	cs(0);
	CHECK(w5 == 0x1234 && w6 == 0xbeef, "read back %04x %04x", w5, w6);
	CHECK(e.data[10] == 0x34 && e.data[11] == 0x12, "little-endian cells");

	command(0, 0x00);   /* EWDS */
	cs(0);
	write_word(5, 0);
	now += (uint64_t)47250 << 16;
	command(2, 5);
	CHECK(read_bits(16) == 0x1234, "write after lock ignored");
	cs(0);

	printf("eeprom93: %s\n", fails ? "FAILED" : "ok");
	return fails ? 1 : 0;
}
