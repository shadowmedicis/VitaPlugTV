/* 24C16 serial EEPROM: page write and random read through a bit-banged I2C master,
 * as the GKR games drive it through GPIO port C. Part of VitaPlugTV, GPL-3.0-or-later. */
#include "../../src/emu/machine/i2cmem.h"

#include <stdio.h>

static I2cMem e;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void scl(int v) { i2cmem_write_scl(&e, v); }
static void sda(int v) { i2cmem_write_sda(&e, v); }
static void start(void) { sda(1); scl(1); sda(0); scl(0); }
static void stop(void) { sda(0); scl(1); sda(1); }
static int put(int byte)
{
	for (int b = 7; b >= 0; b--) { sda((byte >> b) & 1); scl(1); scl(0); }
	sda(1); scl(1);
	const int ack = !i2cmem_read_sda(&e);
	scl(0);
	return ack;
}
static int get(int last)
{
	int v = 0;
	for (int b = 7; b >= 0; b--) { scl(1); v = (v << 1) | i2cmem_read_sda(&e); scl(0); }
	sda(last ? 1 : 0); scl(1); scl(0); sda(1);
	return v;
}

int main(void)
{
	i2cmem_init_24c16(&e);
	CHECK(e.data[0x123] == 0xff, "blank EEPROM reads 0xff");

	/* page write of 3 bytes at 0x1f0 (block 1, word address 0xf0) */
	start();
	CHECK(put(0xa0 | (1 << 1)), "devsel ack");
	CHECK(put(0xf0), "address ack");
	CHECK(put(0x11) && put(0x22) && put(0x33), "data ack");
	stop();
	CHECK(e.data[0x1f0] == 0x11 && e.data[0x1f1] == 0x22 && e.data[0x1f2] == 0x33, "page write lands on stop");
	CHECK(e.dirty, "dirty flag set");

	/* random read: dummy write of the address, repeated start, read 3 bytes */
	start(); put(0xa2); put(0xf0);
	start(); CHECK(put(0xa3), "read devsel ack");
	const int a = get(0), b = get(0), c = get(1);
	stop();
	CHECK(a == 0x11 && b == 0x22 && c == 0x33, "read back %02x %02x %02x", a, b, c);

	/* page wrap: 16-byte pages, writing past the end wraps inside the page */
	start(); put(0xa0); put(0x0e); put(0xaa); put(0xbb); put(0xcc); stop();
	CHECK(e.data[0x0e] == 0xaa && e.data[0x0f] == 0xbb && e.data[0x00] == 0xcc, "page wrap");

	printf("i2cmem: %s\n", fails ? "FAILED" : "all passed");
	return fails ? 1 : 0;
}
