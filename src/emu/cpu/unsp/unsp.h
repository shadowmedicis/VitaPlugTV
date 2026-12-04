// license:GPL-2.0+
// copyright-holders:Segher Boessenkool, Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus u'nSP interpreter - C port for VitaPlugTV

    Ported from MAME src/devices/cpu/unsp/{unsp.cpp,unsp.h,unspdefs.h,
    unsp_jumps.cpp,unsp_other.cpp,unsp_fxxx.cpp,unsp_exxx.cpp}
    (MAME commit d2cacf0864f4687298864d91eefa7eeb76ce477e, see docs/AUDIT.md).

    Copyright 2008-2017  Segher Boessenkool  <segher@kernel.crashing.org>
    Licensed under the terms of the GNU GPL, version 2 or later
    http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
    Ported to MAME framework by Ryan Holtz.

    VitaPlugTV changes: MAME device framework removed (plain C struct and
    bus callbacks), DRC removed (interpreter only), fatal errors on unknown
    opcodes replaced by a halted state that the machine reports.

*****************************************************************************/
#ifndef VPTV_UNSP_H
#define VPTV_UNSP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* register indexes (MAME REG_*) */
enum { UNSP_REG_SP = 0, UNSP_REG_R1, UNSP_REG_R2, UNSP_REG_R3, UNSP_REG_R4, UNSP_REG_BP, UNSP_REG_SR, UNSP_REG_PC };

/* interrupt lines (MAME UNSP_*_LINE) */
enum {
	UNSP_FIQ_LINE = 0,
	UNSP_IRQ0_LINE, UNSP_IRQ1_LINE, UNSP_IRQ2_LINE, UNSP_IRQ3_LINE,
	UNSP_IRQ4_LINE, UNSP_IRQ5_LINE, UNSP_IRQ6_LINE, UNSP_IRQ7_LINE,
	UNSP_BRK_LINE,
	UNSP_NUM_LINES
};

/* SR flag bits (unspdefs.h) */
#define UNSP_N  0x0200
#define UNSP_Z  0x0100
#define UNSP_S  0x0080
#define UNSP_C  0x0040

/* Plain-data CPU state: copyable as is for save states. */
typedef struct {
	uint32_t r[8];          /* SP R1 R2 R3 R4 BP SR PC (16-bit values) */
	uint32_t secbank[4];
	uint32_t enable_irq, enable_fiq, fir_move;
	uint32_t fiq, irq, sirq;
	uint32_t sb, aq, fra, bnk, ine, pri;
	uint32_t divq_bit, divq_dividend, divq_divisor, divq_a;
	int32_t  icount;
	uint32_t halted;        /* 1 after an unimplemented opcode (MAME: fatalerror) */
	uint32_t bad_pc;        /* LPC of the faulting opcode */
	uint16_t bad_op[3];
	uint16_t iso;           /* 10 = u'nSP 1.0 (SPG24x in MAME), 12 = 1.2 */
	uint16_t vectorbase, bootvectorbase;
	uint16_t pad;
} UnspState;

typedef uint16_t (*unsp_read16_fn)(void *ctx, uint32_t addr);
typedef void     (*unsp_write16_fn)(void *ctx, uint32_t addr, uint16_t data);
typedef void     (*unsp_trace_fn)(void *user, uint32_t lpc, uint16_t op, const UnspState *s);

typedef struct {
	UnspState s;
	void *ctx;
	unsp_read16_fn  read16;
	unsp_write16_fn write16;
	unsp_trace_fn   trace;   /* optional, called before each instruction */
	void *trace_user;
	int32_t slice_start;     /* icount at the start of the current slice */
	uint64_t instructions;   /* executed instructions (diagnostics) */

	/* VitaPlugTV: direct reads of ROM (>= 0x4000) and work RAM (< 0x2800), skipping the bus callback */
	const uint16_t *fast_rom;
	uint32_t fast_rom_mask;
	uint32_t fast_rom_end;   /* direct ROM reads for 0x4000 <= address < fast_rom_end */
	const uint16_t *fast_ram;

	/* VitaPlugTV: idle-loop skipping. A short backward loop that comes back to its head with the
	 * exact same CPU state, without any write nor any I/O read in between, can only repeat itself
	 * until the next event (which always falls between two unsp_execute calls): the remaining whole
	 * iterations of the slice are consumed at once. The result is bit-identical to running them. */
	int idle_skip;           /* enabled by default */
	int idle_valid;
	uint32_t idle_lpc;
	uint32_t touched;        /* set by writes and by reads outside ROM / work RAM */
	UnspState idle_snap;
	uint64_t idle_cycles;    /* cycles skipped (diagnostics) */
	int32_t insn_icount;     /* icount when the current instruction started (its start time) */
	/* direct work-RAM writes (< 0x2800): before one, if insn_icount <= sync_icount, sync(ctx) runs
	 * (the machine's lazy audio must catch up first) */
	uint16_t *fast_ram_w;
	int32_t sync_icount;
	void (*sync)(void *ctx);
} UnspCpu;

void unsp_init(UnspCpu *c, int iso, void *ctx, unsp_read16_fn rd, unsp_write16_fn wr);
void unsp_reset(UnspCpu *c);
void unsp_idle_forget(UnspCpu *c);   /* after the machine state was replaced (state load) */
/* rom: ROM words seen at addresses >= 0x4000 through (addr & rom_mask); ram: words at 0..0x27ff.
 * The bus callbacks still get every other access. NULL disables the fast path. */
void unsp_set_fast_memory(UnspCpu *c, const uint16_t *rom, uint32_t rom_mask, const uint16_t *ram);
/* Runs at least `cycles` cycles (the overshoot is carried to the next call).
 * Returns the cycles consumed by this call. */
int  unsp_execute(UnspCpu *c, int cycles);
/* the same with 0x1000 words of direct work RAM instead of 0x2800 (SPG110 memory map) */
int  unsp_execute_ram1000(UnspCpu *c, int cycles);
/* Cycles consumed so far in the current unsp_execute slice (for timing reads during execution). */
int  unsp_slice_elapsed(const UnspCpu *c);
void unsp_set_line(UnspCpu *c, int line, int state);
uint16_t unsp_get_ds(const UnspCpu *c);
void unsp_set_ds(UnspCpu *c, uint16_t ds);
uint16_t unsp_get_fr(const UnspCpu *c);
void unsp_set_fr(UnspCpu *c, uint16_t fr);
uint32_t unsp_lpc(const UnspCpu *c);
uint8_t unsp_get_csb(const UnspCpu *c);

#ifdef __cplusplus
}
#endif
#endif
