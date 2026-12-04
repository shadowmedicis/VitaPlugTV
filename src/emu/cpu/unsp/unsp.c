// license:GPL-2.0+
// copyright-holders:Segher Boessenkool, Ryan Holtz, David Haywood
/*****************************************************************************

    SunPlus u'nSP interpreter - C port for VitaPlugTV (see unsp.h for origin)

    Copyright 2008-2017  Segher Boessenkool  <segher@kernel.crashing.org>
    Licensed under the terms of the GNU GPL, version 2 or later
    Ported to MAME framework by Ryan Holtz

    Notes (MAME): R3 and R4 together are 'MR' with R4 being the upper part
    of the 32-bit reg.

    Every opcode handler below mirrors the MAME function named in its
    comment; cycle counts are MAME's.

*****************************************************************************/
#include "unsp.h"

#include <limits.h>
#include <string.h>

/* VitaPlugTV: the interpreter is compiled once per work-RAM size, as a constant (a limit read from
 * memory cost ~1 % on the console): this file for the SPG24x (0x2800 words, unsp_execute), and
 * unsp_ram1000.c includes it again for the SPG110 (0x1000 words, unsp_execute_ram1000) with only
 * the execution path. */
#ifndef UNSP_RAM_END
#define UNSP_RAM_END 0x2800
#define UNSP_EXECUTE unsp_execute
#define UNSP_PUBLIC 1
#endif

#define R       (c->s.r)
#define S       (c->s)
#define BIT(x, n) (((x) >> (n)) & 1)

#define REG_SP UNSP_REG_SP
#define REG_R1 UNSP_REG_R1
#define REG_R2 UNSP_REG_R2
#define REG_R3 UNSP_REG_R3
#define REG_R4 UNSP_REG_R4
#define REG_BP UNSP_REG_BP
#define REG_SR UNSP_REG_SR
#define REG_PC UNSP_REG_PC

#define UNSP_N_SHIFT 9
#define UNSP_S_SHIFT 7

#define LPC        ((((uint32_t)R[REG_SR] & 0x3f) << 16) | R[REG_PC])
#define LREG_I(rg) ((((uint32_t)R[REG_SR] << 6) & 0x3f0000) | R[rg])

static inline uint16_t rd16(UnspCpu *c, uint32_t a)
{
	a &= 0x3fffff;
	if (a >= 0x4000) {
		if (c->fast_rom && a < c->fast_rom_end)
			return c->fast_rom[a & c->fast_rom_mask];
	} else if (a < UNSP_RAM_END && c->fast_ram) {
		return c->fast_ram[a];
	}
	c->touched = 1;
	return c->read16(c->ctx, a);
}
static inline void wr16(UnspCpu *c, uint32_t a, uint16_t d)
{
	c->touched = 1;
	a &= 0x3fffff;
	if (a < UNSP_RAM_END && c->fast_ram_w) {
		if (c->insn_icount <= c->sync_icount)
			c->sync(c->ctx);
		c->fast_ram_w[a] = d;
		return;
	}
	c->write16(c->ctx, a, d);
}

static __attribute__((noinline)) void add_lpc_slow(UnspCpu *c, int32_t offset)
{
	const uint32_t new_lpc = LPC + offset;
	R[REG_PC] = (uint16_t)new_lpc;
	R[REG_SR] &= 0xffc0;
	R[REG_SR] |= (new_lpc >> 16) & 0x3f;
}

static inline void add_lpc(UnspCpu *c, int32_t offset)
{
	/* common case: the 16-bit PC does not wrap, the code segment bits of SR stay as they are
	 * (a negative offset wraps the unsigned sum above 0xffff and takes the full path) */
	const uint32_t pc = R[REG_PC] + (uint32_t)offset;
	if (__builtin_expect(pc <= 0xffff, 1))
		R[REG_PC] = pc;
	else
		add_lpc_slow(c, offset);
}

static void unimplemented(UnspCpu *c, uint16_t op, uint16_t x1, uint16_t x2)
{
	/* MAME: fatalerror("UNSP: unknown opcode ...") - here the CPU halts and the machine reports it */
	if (!S.halted) {
		S.halted = 1;
		S.bad_pc = (LPC - 1) & 0x3fffff;
		S.bad_op[0] = op; S.bad_op[1] = x1; S.bad_op[2] = x2;
	}
}

/* flags computed in a register, stored once (same bits as MAME's sequence of |=) */
static inline void update_nzsc(UnspCpu *c, uint32_t value, uint16_t r0, uint16_t r1)
{
	const uint32_t cy = (value >> 16) & 1;
	uint32_t sr = R[REG_SR] & ~(uint32_t)(UNSP_N | UNSP_Z | UNSP_S | UNSP_C);
	sr |= (cy ^ (((uint32_t)(r0 ^ r1) >> 15) & 1)) << 7;   /* S: BIT(value,16) != BIT(r0^r1,15) */
	sr |= ((value >> 15) & 1) << 9;                         /* N */
	sr |= (uint32_t)((uint16_t)value == 0) << 8;            /* Z */
	sr |= cy << 6;                                          /* C */
	R[REG_SR] = sr;
}

static inline void update_nz(UnspCpu *c, uint32_t value)
{
	uint32_t sr = R[REG_SR] & ~(uint32_t)(UNSP_N | UNSP_Z);
	sr |= ((value >> 15) & 1) << 9;
	sr |= (uint32_t)((uint16_t)value == 0) << 8;
	R[REG_SR] = sr;
}

static inline void push(UnspCpu *c, uint32_t value, uint32_t *reg)
{
	wr16(c, *reg, (uint16_t)value);
	*reg = (uint16_t)(*reg - 1);
}

static inline uint16_t pop(UnspCpu *c, uint32_t *reg)
{
	*reg = (uint16_t)(*reg + 1);
	return rd16(c, *reg);
}

static inline void swap32(uint32_t *a, uint32_t *b) { uint32_t t = *a; *a = *b; *b = t; }

#if UNSP_PUBLIC
uint16_t unsp_get_ds(const UnspCpu *c) { return (c->s.r[REG_SR] >> 10) & 0x3f; }

void unsp_set_ds(UnspCpu *c, uint16_t ds)
{
	R[REG_SR] &= 0x03ff;
	R[REG_SR] |= (uint32_t)(ds & 0x3f) << 10;
}

void unsp_set_fr(UnspCpu *c, uint16_t fr)
{
	S.aq = BIT(fr, 14);
	const uint32_t old_bank = S.bnk;
	S.bnk = BIT(fr, 13);
	if (S.bnk != old_bank) {
		swap32(&R[REG_R1], &S.secbank[0]);
		swap32(&R[REG_R2], &S.secbank[1]);
		swap32(&R[REG_R3], &S.secbank[2]);
		swap32(&R[REG_R4], &S.secbank[3]);
	}
	S.fra = BIT(fr, 12);
	S.fir_move = BIT(fr, 11);
	S.sb = (fr >> 7) & 0xf;
	S.enable_fiq = BIT(fr, 6);
	S.enable_irq = BIT(fr, 5);
	S.ine = BIT(fr, 4);
	S.pri = fr & 0xf;
}

uint16_t unsp_get_fr(const UnspCpu *c)
{
	uint16_t fr = (uint16_t)(c->s.aq << 14);
	fr |= c->s.bnk << 13;
	fr |= c->s.fra << 12;
	fr |= c->s.fir_move << 11;
	fr |= c->s.sb << 7;
	fr |= c->s.enable_fiq << 6;
	fr |= c->s.enable_irq << 5;
	fr |= c->s.ine << 4;
	fr |= c->s.pri;
	return fr;
}

uint32_t unsp_lpc(const UnspCpu *c) { return ((c->s.r[REG_SR] & 0x3f) << 16) | c->s.r[REG_PC]; }

uint8_t unsp_get_csb(const UnspCpu *c) { return (uint8_t)(1 << ((unsp_lpc(c) >> 20) & 3)); }
#endif

/* ---- interrupts (unsp.cpp trigger_fiq / trigger_irq / check_irqs) ---- */

static inline void trigger_fiq(UnspCpu *c)
{
	if (!S.enable_fiq || S.fiq)
		return;
	S.fiq = 1;
	push(c, R[REG_PC], &R[REG_SP]);
	push(c, R[REG_SR], &R[REG_SP]);
	R[REG_PC] = rd16(c, S.vectorbase + 0x06);
	R[REG_SR] = 0;
}

static inline void trigger_irq(UnspCpu *c, int line)
{
	if ((S.ine == 0 && S.irq == 1) || (int)S.pri <= line || !S.enable_irq)
		return;
	S.irq = 1;
	push(c, R[REG_PC], &R[REG_SP]);
	push(c, R[REG_SR], &R[REG_SP]);
	if (S.ine)
		push(c, unsp_get_fr(c), &R[REG_SP]);
	if (S.ine)
		S.pri = line;
	R[REG_PC] = rd16(c, S.vectorbase + 0x08 + line);
	R[REG_SR] = 0;
}

static inline void check_irqs(UnspCpu *c)
{
	if (!S.sirq)
		return;
	int highest_irq = -1;
	for (int i = 0; i <= 8; i++) {
		if (BIT(S.sirq, i)) {
			highest_irq = i;
			break;
		}
	}
	if (highest_irq == UNSP_FIQ_LINE)
		trigger_fiq(c);
	else if (highest_irq > 0)
		trigger_irq(c, highest_irq - 1);
}

#if UNSP_PUBLIC
void unsp_set_line(UnspCpu *c, int inputnum, int state)
{
	/* unsp.cpp set_state_unsynced */
	S.sirq &= ~(1u << inputnum);
	if (!state)
		return;
	if (inputnum >= UNSP_FIQ_LINE && inputnum <= UNSP_IRQ7_LINE)
		S.sirq |= (1u << inputnum);
}
#endif

/* ---- unsp_jumps.cpp execute_jumps ---- */

static void execute_jumps(UnspCpu *c, uint16_t op)
{
	const uint16_t op0 = (op >> 12) & 15;
	const uint16_t op1 = (op >> 6) & 7;
	const uint32_t opimm = op & 0x3f;
	const uint32_t sr = R[REG_SR];
	int take;

	switch (op0) {
	case 0:  take = !(sr & UNSP_C); break;                                   /* JB  */
	case 1:  take = (sr & UNSP_C) != 0; break;                              /* JAE */
	case 2:  take = !(sr & UNSP_S); break;                                   /* JGE */
	case 3:  take = (sr & UNSP_S) != 0; break;                              /* JL  */
	case 4:  take = !(sr & UNSP_Z); break;                                   /* JNE */
	case 5:  take = (sr & UNSP_Z) != 0; break;                              /* JE  */
	case 6:  take = !(sr & UNSP_N); break;                                   /* JPL */
	case 7:  take = (sr & UNSP_N) != 0; break;                              /* JMI */
	case 8:  take = (sr & (UNSP_Z | UNSP_C)) != UNSP_C; break;              /* JBE */
	case 9:  take = (sr & (UNSP_Z | UNSP_C)) == UNSP_C; break;              /* JA  */
	case 10: take = (sr & (UNSP_Z | UNSP_S)) != 0; break;                   /* JLE */
	case 11: take = !(sr & (UNSP_Z | UNSP_S)); break;                        /* JG  */
	case 12: take = ((sr & UNSP_N) >> UNSP_N_SHIFT) == ((sr & UNSP_S) >> UNSP_S_SHIFT); break; /* JVC */
	case 13: take = ((sr & UNSP_N) >> UNSP_N_SHIFT) != ((sr & UNSP_S) >> UNSP_S_SHIFT); break; /* JVS */
	case 14:                                                                 /* JMP */
		add_lpc(c, (op1 == 0) ? (int32_t)opimm : -(int32_t)opimm);
		S.icount -= 4;
		return;
	default:
		unimplemented(c, op, 0, 0);
		return;
	}
	if (take) {
		S.icount -= 4;
		add_lpc(c, (op1 == 0) ? (int32_t)opimm : -(int32_t)opimm);
	} else {
		S.icount -= 2;
	}
}

/* ---- unsp_other.cpp do_basic_alu_ops ---- */

static inline int do_basic_alu_ops(UnspCpu *c, uint16_t op0, uint32_t *lres, uint16_t r0, uint16_t r1, uint32_t r2, int update_flags)
{
	switch (op0) {
	case 0x00: /* Add */
		*lres = (uint32_t)r0 + r1;
		if (update_flags) update_nzsc(c, *lres, r0, r1);
		break;
	case 0x01: { /* Add w/ carry */
		uint32_t cy = (R[REG_SR] & UNSP_C) ? 1 : 0;
		*lres = (uint32_t)r0 + r1 + cy;
		if (update_flags) update_nzsc(c, *lres, r0, r1);
		break;
	}
	case 0x02: /* Subtract */
		*lres = (uint32_t)r0 + (uint16_t)(~r1) + 1u;
		if (update_flags) update_nzsc(c, *lres, r0, (uint16_t)~r1);
		break;
	case 0x03: { /* Subtract w/ carry */
		uint32_t cy = (R[REG_SR] & UNSP_C) ? 1 : 0;
		*lres = (uint32_t)r0 + (uint16_t)(~r1) + cy;
		if (update_flags) update_nzsc(c, *lres, r0, (uint16_t)~r1);
		break;
	}
	case 0x04: /* Compare */
		*lres = (uint32_t)r0 + (uint16_t)(~r1) + 1u;
		if (update_flags) update_nzsc(c, *lres, r0, (uint16_t)~r1);
		return 0;
	case 0x06: /* Negate */
		*lres = (uint32_t)(-(int32_t)r1);
		if (update_flags) update_nz(c, *lres);
		break;
	case 0x08: /* XOR */
		*lres = r0 ^ r1;
		if (update_flags) update_nz(c, *lres);
		break;
	case 0x09: /* Load */
		*lres = r1;
		if (update_flags) update_nz(c, *lres);
		break;
	case 0x0a: /* OR */
		*lres = r0 | r1;
		if (update_flags) update_nz(c, *lres);
		break;
	case 0x0b: /* AND */
		*lres = r0 & r1;
		if (update_flags) update_nz(c, *lres);
		break;
	case 0x0c: /* Test */
		*lres = r0 & r1;
		if (update_flags) update_nz(c, *lres);
		return 0;
	case 0x0d: /* Store */
		wr16(c, r2, r0);
		return 0;
	default:
		/* MAME: illegal ALU optype is only logged (pcp87xx jumps into the middle of an opcode) */
		return 0;
	}
	return 1;
}

/* ---- unsp_other.cpp execute_remaining ---- */

static void execute_remaining(UnspCpu *c, uint16_t op)
{
	uint32_t lres = 0;
	uint16_t r0 = 0;
	uint16_t r1 = 0;
	uint32_t r2 = 0;

	const uint16_t op0 = (op >> 12) & 15;
	const uint16_t opa = (op >> 9) & 7;
	const uint16_t op1 = (op >> 6) & 7;
	const uint16_t opn = (op >> 3) & 7;
	const uint16_t opb = op & 7;

	const uint8_t lower_op = (uint8_t)((op1 << 4) | op0);

	if (lower_op == 0x2d) { /* Push */
		r0 = opn;
		r1 = opa;
		S.icount -= 4 + 2 * r0;
		while (r0--) {
			push(c, r1 < 8 ? R[r1] : 0, &R[opb]); /* MAME reads past R7 here; never reached by real code */
			r1--;
		}
		return;
	} else if (lower_op == 0x29) {
		if (op == 0x9a98) { /* reti */
			S.icount -= 8;
			if (S.ine)
				unsp_set_fr(c, pop(c, &R[REG_SP]));
			R[REG_SR] = pop(c, &R[REG_SP]);
			R[REG_PC] = pop(c, &R[REG_SP]);
			if (S.fiq)
				S.fiq = 0;
			else if (S.irq)
				S.irq = 0;
			return;
		} else { /* pop */
			r0 = opn;
			r1 = opa;
			S.icount -= 4 + 2 * r0;
			while (r0--) {
				const uint16_t v = pop(c, &R[opb]);
				if (++r1 < 8) /* MAME writes m_r[8+] (scratch) when popping past PC */
					R[r1] = v;
			}
			return;
		}
	}

	/* At this point, we should be dealing solely with ALU ops. */
	r0 = (uint16_t)R[opa];

	switch (op1) {
	case 0x00: /* r, [bp+imm6] */
		S.icount -= 6;
		r2 = (uint16_t)(R[REG_BP] + (op & 0x3f));
		if (op0 != 0x0d)
			r1 = rd16(c, r2);
		break;

	case 0x01: /* r, imm6 */
		S.icount -= 2;
		r1 = op & 0x3f;
		break;

	case 0x03: { /* Indirect */
		S.icount -= (opa == 7 ? 7 : 6);
		const uint8_t lsbits = opn & 3;
		if (opn & 4) {
			switch (lsbits) {
			case 0: /* r, [<ds:>r] */
				r2 = LREG_I(opb);
				if (op0 != 0x0d) r1 = rd16(c, r2);
				break;
			case 1: /* r, [<ds:>r--] */
				r2 = LREG_I(opb);
				if (op0 != 0x0d) r1 = rd16(c, r2);
				R[opb] = (uint16_t)(R[opb] - 1);
				if (R[opb] == 0xffff) R[REG_SR] -= 0x0400;
				break;
			case 2: /* r, [<ds:>r++] */
				r2 = LREG_I(opb);
				if (op0 != 0x0d) r1 = rd16(c, r2);
				R[opb] = (uint16_t)(R[opb] + 1);
				if (R[opb] == 0x0000) R[REG_SR] += 0x0400;
				break;
			case 3: /* r, [<ds:>++r] */
				R[opb] = (uint16_t)(R[opb] + 1);
				if (R[opb] == 0x0000) R[REG_SR] += 0x0400;
				r2 = LREG_I(opb);
				if (op0 != 0x0d) r1 = rd16(c, r2);
				break;
			}
		} else {
			switch (lsbits) {
			case 0: /* r, [r] */
				r2 = R[opb];
				if (op0 != 0x0d) r1 = rd16(c, r2);
				break;
			case 1: /* r, [r--] */
				r2 = R[opb];
				if (op0 != 0x0d) r1 = rd16(c, r2);
				R[opb] = (uint16_t)(R[opb] - 1);
				break;
			case 2: /* r, [r++] */
				r2 = R[opb];
				if (op0 != 0x0d) r1 = rd16(c, r2);
				R[opb] = (uint16_t)(R[opb] + 1);
				break;
			case 3: /* r, [++r] */
				R[opb] = (uint16_t)(R[opb] + 1);
				r2 = R[opb];
				if (op0 != 0x0d) r1 = rd16(c, r2);
				break;
			}
		}
		break;
	}

	case 0x04: /* 16-bit ops */
		switch (opn) {
		case 0x00: /* r */
			S.icount -= (opa == 7 ? 5 : 3);
			r1 = (uint16_t)R[opb];
			break;
		case 0x01: /* imm16 */
			S.icount -= (opa == 7 ? 5 : 4);
			r0 = (uint16_t)R[opb];
			r1 = rd16(c, LPC);
			add_lpc(c, 1);
			break;
		case 0x02: /* [imm16] */
			S.icount -= (opa == 7 ? 8 : 7);
			r0 = (uint16_t)R[opb];
			r2 = rd16(c, LPC);
			add_lpc(c, 1);
			if (op0 != 0x0d)
				r1 = rd16(c, r2);
			break;
		case 0x03: /* store [imm16], r */
			S.icount -= (opa == 7 ? 8 : 7);
			r1 = r0;
			r0 = (uint16_t)R[opb];
			r2 = rd16(c, LPC);
			add_lpc(c, 1);
			break;
		default: { /* Shifted ops */
			S.icount -= (opa == 7 ? 5 : 3);
			uint32_t shift = (R[opb] << 4) | S.sb;
			if (shift & 0x80000)
				shift |= 0xf00000;
			shift >>= (opn - 3);
			S.sb = shift & 0x0f;
			r1 = (uint16_t)(shift >> 4);
			break;
		}
		}
		break;

	case 0x05: /* More shifted ops */
		S.icount -= (opa == 7 ? 5 : 3);
		if (opn & 4) { /* Shift right */
			const uint32_t shift = ((R[opb] << 4) | S.sb) >> (opn - 3);
			S.sb = shift & 0x0f;
			r1 = (uint16_t)(shift >> 4);
		} else { /* Shift left */
			const uint32_t shift = ((S.sb << 16) | R[opb]) << (opn + 1);
			S.sb = (shift >> 16) & 0x0f;
			r1 = (uint16_t)shift;
		}
		break;

	case 0x06: { /* Rotated ops */
		S.icount -= (opa == 7 ? 5 : 3);
		uint32_t shift = (((S.sb << 16) | R[opb]) << 4) | S.sb;
		if (opn & 4) { /* Rotate right */
			shift >>= (opn - 3);
			S.sb = shift & 0x0f;
		} else {
			shift <<= (opn + 1);
			S.sb = (shift >> 20) & 0x0f;
		}
		r1 = (uint16_t)(shift >> 4);
		break;
	}

	case 0x07: /* Direct 6 */
		S.icount -= (opa == 7 ? 6 : 5);
		r2 = op & 0x3f;
		r1 = rd16(c, r2);
		break;

	default:
		break;
	}

	if (do_basic_alu_ops(c, op0, &lres, r0, r1, r2, (opa != 7))) {
		if (op1 == 0x04 && opn == 0x03) /* store [imm16], r */
			wr16(c, r2, (uint16_t)lres);
		else
			R[opa] = (uint16_t)lres;
	}
}

/* ---- unsp_fxxx.cpp ---- */

static void execute_fxxx_000_group(UnspCpu *c, uint16_t op)
{
	if (((op & 0xffc0) == 0xfe00) && S.iso >= 12) { unsp_set_ds(c, op & 0x003f); return; }
	else if (((op & 0xf1f8) == 0xf020) && S.iso >= 12) { R[op & 0x7] = unsp_get_ds(c); return; }
	else if (((op & 0xf1f8) == 0xf028) && S.iso >= 12) { unsp_set_ds(c, (uint16_t)R[op & 0x7]); return; }
	else if (((op & 0xf1f8) == 0xf030) && S.iso >= 12) { R[op & 0x7] = unsp_get_fr(c); return; }
	else if (((op & 0xf1f8) == 0xf038) && S.iso >= 12) { unsp_set_fr(c, (uint16_t)R[op & 0x7]); return; }

	/* MUL us ( signed * unsigned ) */
	const uint16_t opa = (op >> 9) & 7;
	const uint16_t opb = op & 7;
	S.icount -= 12;
	uint32_t lres = R[opa] * R[opb];
	if (R[opb] & 0x8000)
		lres -= R[opa] << 16;
	R[REG_R4] = lres >> 16;
	R[REG_R3] = (uint16_t)lres;
}

static void execute_fxxx_001_group(UnspCpu *c, uint16_t op)
{
	/* CALL16 */
	if ((op & 0xf3c0) == 0xf040) {
		S.icount -= 9;
		uint16_t r1 = rd16(c, LPC);
		add_lpc(c, 1);
		push(c, R[REG_PC], &R[REG_SP]);
		push(c, R[REG_SR], &R[REG_SP]);
		R[REG_PC] = r1;
		R[REG_SR] &= 0xffc0;
		R[REG_SR] |= op & 0x3f;
		return;
	}
	/* MEM bitop {ds:}[A16] is ISA 2.0 only in MAME: not reachable on the SPG24x (iso 10/12) */
	unimplemented(c, op, rd16(c, LPC), 0);
}

static void execute_fxxx_010_group(UnspCpu *c, uint16_t op)
{
	/* JMPF (MAME: "apparently 1.2 and above, but jak_capb needs it") */
	if ((op & 0xffc0) == 0xfe80) {
		S.icount -= 5;
		R[REG_PC] = rd16(c, LPC);
		R[REG_SR] &= 0xffc0;
		R[REG_SR] |= op & 0x3f;
		return;
	}
	/* MULS us: unimplemented in MAME */
	unimplemented(c, op, 0, 0);
}

static void execute_fxxx_011_group(UnspCpu *c, uint16_t op)
{
	/* JMPR (1.2+) */
	if (((op & 0xffc0) == 0xfec0) && S.iso >= 12) {
		S.icount -= 5;
		R[REG_PC] = R[REG_R3];
		R[REG_SR] &= 0xffc0;
		R[REG_SR] |= R[REG_R4] & 0x3f;
		return;
	}
	unimplemented(c, op, 0, 0);
}

static void execute_fxxx_100_group(UnspCpu *c, uint16_t op)
{
	/* MUL ss (signed * signed) */
	if ((op & 0xf1f8) == 0xf108) {
		const uint16_t opa = (op >> 9) & 7;
		const uint16_t opb = op & 7;
		S.icount -= 12;
		uint32_t lres = R[opa] * R[opb];
		if (R[opb] & 0x8000)
			lres -= R[opa] << 16;
		if (R[opa] & 0x8000)
			lres -= R[opb] << 16;
		R[REG_R4] = lres >> 16;
		R[REG_R3] = (uint16_t)lres;
		return;
	}
	unimplemented(c, op, 0, 0);
}

static void execute_divq(UnspCpu *c)
{
	/* unsp_12_device::execute_divq */
	if (S.divq_bit == UINT32_MAX) {
		S.divq_bit = 15;
		S.divq_dividend = (R[REG_R4] << 16) | R[REG_R3];
		S.divq_divisor = R[REG_R2];
		S.divq_a = 0;
	}
	S.aq = BIT(S.divq_a, 31);
	if (S.aq)
		S.divq_a += S.divq_a + BIT(S.divq_dividend, 15) + S.divq_divisor;
	else
		S.divq_a += S.divq_a + BIT(S.divq_dividend, 15) - S.divq_divisor;
	S.divq_dividend <<= 1;
	S.divq_dividend++;
	S.divq_dividend ^= BIT(S.divq_a, 31);
	R[REG_R3] = (uint16_t)S.divq_dividend;
	S.divq_bit--;
}

static int clz16(uint16_t v) { int n = 0; for (int b = 15; b >= 0 && !((v >> b) & 1); b--) n++; return n; }

static void execute_fxxx_101_group(UnspCpu *c, uint16_t op)
{
	/* the opcode table repeats every 0x200 (bits 9-11 are "don't care") */
	const uint16_t key = op & 0xf17f;

	if (S.iso >= 12) {
		/* unsp_12_device::execute_fxxx_101_group */
		int handled = 1;
		S.icount -= 1;
		switch (key) {
		case 0xf146: S.fra = 0; break;
		case 0xf147: S.fra = 1; break;
		case 0xf14a:
			if (S.bnk) {
				swap32(&R[REG_R1], &S.secbank[0]); swap32(&R[REG_R2], &S.secbank[1]);
				swap32(&R[REG_R3], &S.secbank[2]); swap32(&R[REG_R4], &S.secbank[3]);
			}
			S.bnk = 0;
			break;
		case 0xf14b:
			if (S.bnk == 0) {
				swap32(&R[REG_R1], &S.secbank[0]); swap32(&R[REG_R2], &S.secbank[1]);
				swap32(&R[REG_R3], &S.secbank[2]); swap32(&R[REG_R4], &S.secbank[3]);
			}
			S.bnk = 1;
			break;
		case 0xf14d: S.ine = 0; break;
		case 0xf14f: S.ine = 1; break;
		case 0xf144: S.fir_move = 1; break;
		case 0xf145: S.fir_move = 0; break;
		case 0xf161: case 0xf169: case 0xf171: case 0xf179: { /* CALLR */
			uint32_t addr = R[REG_R3] | ((R[REG_R4] & 0x3f) << 16);
			push(c, R[REG_PC], &R[REG_SP]);
			push(c, R[REG_SR], &R[REG_SP]);
			R[REG_PC] = addr & 0x0000ffff;
			R[REG_SR] &= 0xffc0;
			R[REG_SR] |= ((addr & 0x003f0000) >> 16);
			break;
		}
		case 0xf162: case 0xf16a: case 0xf172: case 0xf17a: /* DIVS: unimplemented in MAME */
			unimplemented(c, op, 0, 0);
			break;
		case 0xf163: case 0xf16b: case 0xf173: case 0xf17b:
			execute_divq(c);
			break;
		case 0xf164: case 0xf16c: case 0xf174: case 0xf17c: { /* EXP */
			uint16_t r4 = (uint16_t)R[REG_R4];
			if (r4 & 0x8000) R[REG_R2] = (uint16_t)(clz16((uint16_t)~r4) - 1);
			else R[REG_R2] = (uint16_t)(clz16(r4) - 1);
			break;
		}
		default:
			handled = 0; /* falls through to the 1.0 table (MAME charges both: 1 + 2 cycles) */
			break;
		}
		if (handled)
			return;
	}

	/* unsp_device::execute_fxxx_101_group */
	S.icount -= 2;
	switch (key) {
	case 0xf140: S.enable_irq = 0; S.enable_fiq = 0; return;
	case 0xf141: S.enable_irq = 1; S.enable_fiq = 0; return;
	case 0xf142: S.enable_irq = 0; S.enable_fiq = 1; return;
	case 0xf143: S.enable_irq = 1; S.enable_fiq = 1; return;
	case 0xf144: S.fir_move = 1; return;
	case 0xf145: S.fir_move = 0; return;
	case 0xf160: case 0xf168: case 0xf170: case 0xf178: /* break (call vector fff5?) - unimplemented in MAME */
		unimplemented(c, op, 0, 0);
		return;
	case 0xf165: case 0xf16d: case 0xf175: case 0xf17d: /* nop */
		return;
	/* "these are in code that otherwise seems like ISA1.0 / 1.1 (jak_disf for example)" */
	case 0xf148: S.enable_irq = 0; return;
	case 0xf149: S.enable_irq = 1; return;
	case 0xf14c: S.enable_fiq = 0; return;
	case 0xf14e: S.enable_fiq = 1; return;
	default:
		unimplemented(c, op, 0, 0);
		return;
	}
}

static void execute_muls_ss(UnspCpu *c, uint16_t rd, uint16_t rs, uint16_t size)
{
	const uint32_t rdv = R[rd];
	const uint32_t rsv = R[rs];
	int64_t lres = 0;
	uint16_t values[16];
	for (uint16_t i = 0; i < size; i++) {
		values[i] = rd16(c, rdv + i);
		const uint16_t rhs = rd16(c, rsv + i);
		uint32_t tres = (uint32_t)values[i] * rhs;
		if (values[i] & 0x8000)
			tres -= (uint32_t)rhs << 16;
		if (rhs & 0x8000)
			tres -= (uint32_t)values[i] << 16;
		lres += (int64_t)(int32_t)tres;
	}
	S.sb = 0;
	if (S.fir_move) {
		for (uint16_t i = size - 1; i > 0; i--)
			wr16(c, rdv + i, values[i - 1]);
	}
	R[rd] += size;
	R[rs] += size;
	R[REG_R4] = (uint16_t)(lres >> 16);
	R[REG_R3] = (uint16_t)lres;
}

static void execute_fxxx_110_group(UnspCpu *c, uint16_t op)
{
	/* EXTOP (0xff80) is ISA 2.0 only; MULS ss with the upper size bit clear */
	const uint16_t size = ((op >> 3) & 7) ? ((op >> 3) & 7) : 16;
	execute_muls_ss(c, (op >> 9) & 7, op & 7, size);
}

static void execute_fxxx_111_group(UnspCpu *c, uint16_t op)
{
	execute_muls_ss(c, (op >> 9) & 7, op & 7, ((op >> 3) & 7) + 8);
}

static void execute_fxxx_group(UnspCpu *c, uint16_t op)
{
	switch ((op & 0x01c0) >> 6) {
	case 0x0: execute_fxxx_000_group(c, op); return;
	case 0x1: execute_fxxx_001_group(c, op); return;
	case 0x2: execute_fxxx_010_group(c, op); return;
	case 0x3: execute_fxxx_011_group(c, op); return;
	case 0x4: execute_fxxx_100_group(c, op); return;
	case 0x5: execute_fxxx_101_group(c, op); return;
	case 0x6: execute_fxxx_110_group(c, op); return;
	case 0x7: execute_fxxx_111_group(c, op); return;
	}
}

/* ---- unsp_exxx.cpp (unsp_12_device::execute_exxx_group; ISA 1.0 has none) ---- */

static void bitop_reg(UnspCpu *c, uint8_t bitop, uint8_t rd, uint8_t offset)
{
	R[REG_SR] &= ~UNSP_Z;
	R[REG_SR] |= BIT(R[rd], offset) ? 0 : UNSP_Z;
	switch (bitop) {
	case 1: R[rd] |= (1u << offset); break;
	case 2: R[rd] &= ~(1u << offset); break;
	case 3: R[rd] ^= (1u << offset); break;
	}
}

static void bitop_mem(UnspCpu *c, uint8_t bitop, uint32_t addr, uint8_t offset)
{
	const uint16_t orig = rd16(c, addr);
	R[REG_SR] &= ~UNSP_Z;
	R[REG_SR] |= BIT(orig, offset) ? 0 : UNSP_Z;
	switch (bitop) {
	case 1: wr16(c, addr, orig | (1u << offset)); break;
	case 2: wr16(c, addr, orig & ~(1u << offset)); break;
	case 3: wr16(c, addr, orig ^ (1u << offset)); break;
	}
}

static void execute_exxx_group(UnspCpu *c, uint16_t op)
{
	if (S.iso < 12) {
		unimplemented(c, op, 0, 0);
		return;
	}
	const uint8_t bitop = (op & 0x0030) >> 4;
	const uint8_t rd = (op & 0x0e00) >> 9;
	if ((op & 0xf1c8) == 0xe000) { bitop_reg(c, bitop, rd, R[op & 7] & 0xf); return; }
	if ((op & 0xf1c0) == 0xe040) { bitop_reg(c, bitop, rd, op & 0xf); return; }
	if ((op & 0xf1c0) == 0xe180) { bitop_mem(c, bitop, (uint16_t)R[rd], op & 0xf); return; }
	if ((op & 0xf1c0) == 0xe1c0) { bitop_mem(c, bitop, R[rd] | ((uint32_t)unsp_get_ds(c) << 16), op & 0xf); return; }
	if ((op & 0xf1c8) == 0xe100) { bitop_mem(c, bitop, (uint16_t)R[rd], R[op & 7] & 0xf); return; }
	if ((op & 0xf1c8) == 0xe140) { bitop_mem(c, bitop, R[rd] | ((uint32_t)unsp_get_ds(c) << 16), R[op & 7] & 0xf); return; }
	if ((op & 0xf1f8) == 0xe008) { /* MUL uu */
		const uint16_t opa = (op >> 9) & 7, opb = op & 7;
		S.icount -= 12;
		uint32_t lres = R[opa] * R[opb];
		R[REG_R4] = lres >> 16;
		R[REG_R3] = (uint16_t)lres;
		return;
	}
	if ((op & 0xf180) == 0xe080) { unimplemented(c, op, 0, 0); return; } /* MULS uu/su: unimplemented in MAME */
	if ((op & 0xf188) == 0xe108) { /* 16 bit shift */
		const uint8_t shift = (op & 0x0070) >> 4;
		const uint8_t rs = op & 7;
		const int sh = R[rs] & 0x1f;
		switch (shift) {
		case 0: { int16_t v = (int16_t)(uint16_t)R[rd]; R[rd] = (uint32_t)(v >> sh); return; } /* asr (MAME keeps 32-bit) */
		case 1: { int32_t v = (int32_t)(R[rd] << 16); uint32_t res = (uint32_t)(v >> sh);
			R[REG_R3] |= (uint16_t)res; R[REG_R4] = (uint16_t)(res >> 16); return; } /* asror */
		case 2: R[rd] = (uint16_t)((uint16_t)R[rd] << sh); return; /* lsl */
		case 3: { uint32_t res = (uint32_t)(uint16_t)R[rd] << sh;
			R[REG_R3] = (uint16_t)res; R[REG_R4] |= (uint16_t)(res >> 16); return; } /* lslor */
		case 4: R[rd] = (uint16_t)((uint16_t)R[rd] >> sh); return; /* lsr */
		case 5: { uint32_t res = (R[rd] << 16) >> sh;
			R[REG_R3] |= (uint16_t)res; R[REG_R4] = (uint16_t)(res >> 16); return; } /* lsror */
		default: unimplemented(c, op, 0, 0); return; /* rol / ror: unimplemented in MAME */
		}
	}
	unimplemented(c, op, 0, 0);
}

/* ---- unsp.cpp execute_one / execute_run ---- */

static inline void execute_one(UnspCpu *c, uint16_t op)
{
	const uint16_t op0 = (op >> 12) & 15;
	const uint16_t opa = (op >> 9) & 7;
	const uint16_t op1 = (op >> 6) & 7;

	if (op0 == 0xf) { execute_fxxx_group(c, op); return; }
	if (op0 < 0xf && opa == 0x7 && op1 < 2) { execute_jumps(c, op); return; }
	if (op0 == 0xe) { execute_exxx_group(c, op); return; }
	execute_remaining(c, op);
}

#if UNSP_PUBLIC
void unsp_init(UnspCpu *c, int iso, void *ctx, unsp_read16_fn rd, unsp_write16_fn wr)
{
	memset(c, 0, sizeof(*c));
	c->s.iso = (uint16_t)iso;
	c->s.vectorbase = 0xfff0;
	c->s.bootvectorbase = 0xfff0;
	c->ctx = ctx;
	c->read16 = rd;
	c->write16 = wr;
	c->idle_skip = 1;
	c->sync_icount = INT32_MIN;
}

void unsp_set_fast_memory(UnspCpu *c, const uint16_t *rom, uint32_t rom_mask, const uint16_t *ram)
{
	c->fast_rom = rom;
	c->fast_rom_mask = rom_mask;
	if (!c->fast_rom_end)
		c->fast_rom_end = 0x400000;
	c->fast_ram = ram;
}

#endif

/* same CPU state, icount aside */
static inline int idle_same_state(UnspCpu *c)
{
	c->idle_snap.icount = S.icount;
	return memcmp(&c->idle_snap, &S, sizeof(S)) == 0;
}

#if UNSP_PUBLIC
void unsp_idle_forget(UnspCpu *c) { c->idle_valid = 0; }

void unsp_reset(UnspCpu *c)
{
	c->idle_valid = 0;
	const uint16_t iso = c->s.iso, vb = c->s.vectorbase, bvb = c->s.bootvectorbase;
	memset(&c->s, 0, sizeof(c->s));
	c->s.iso = iso; c->s.vectorbase = vb; c->s.bootvectorbase = bvb;
	R[REG_PC] = rd16(c, (uint32_t)bvb + 0x7);
	S.enable_irq = 0;
	S.enable_fiq = 0;
	S.fir_move = 1;
	S.pri = 8;
	S.divq_bit = UINT32_MAX;
}

#endif

/* The loop, instantiated with constant flags: the play path has no trace test (Vita cost model:
 * ~45 ARM instructions of bookkeeping per emulated instruction before this) */
static inline __attribute__((always_inline)) void run_loop(UnspCpu *c, const int traced, int skip)
{
	uint32_t n = 0;   /* executed instructions, added to c->instructions once per slice */
	while (S.icount > 0) {
		const uint32_t lpc = LPC;
		const uint16_t op = rd16(c, lpc);
		if (traced && c->trace)
			c->trace(c->trace_user, lpc, op, &c->s);
		c->insn_icount = S.icount;
		add_lpc(c, 1);
		execute_one(c, op);
		n++;
		if (op != 0x9a98)
			check_irqs(c);
		if (S.halted) {
			S.icount = 0;
			break;
		}
		/* only a backward jump lowers the 16-bit PC (a loop that crosses a 64K segment is not
		 * seen: it is just not skipped) */
		if (skip && (uint16_t)R[REG_PC] < (uint16_t)lpc) {
			const uint32_t head = LPC;
			if (head < lpc && lpc - head <= 64) {   /* short backward branch: a loop head */
				if (head != c->idle_lpc || c->touched) {
					/* another loop, or this iteration wrote / read I/O: no snapshot (no copy either) */
					c->idle_lpc = head;
					c->idle_valid = 0;
				} else if (!c->idle_valid) {
					/* a clean iteration: take the snapshot, compare at the next pass */
					memcpy(&c->idle_snap, &S, sizeof(S));
					c->idle_valid = 1;
				} else {
					const int32_t per = c->idle_snap.icount - S.icount;   /* cycles of one iteration */
					if (per > 0 && idle_same_state(c)) {
						if (S.icount > per) {
							const int32_t k = (S.icount - 1) / per;
							S.icount -= k * per;
							c->idle_cycles += (uint64_t)k * (uint32_t)per;
						}
						c->idle_snap.icount = S.icount;   /* same state: the snapshot stays valid */
					} else {
						memcpy(&c->idle_snap, &S, sizeof(S));
					}
				}
				c->touched = 0;
			}
		}
	}
	c->instructions += n;
}

int UNSP_EXECUTE(UnspCpu *c, int cycles)
{
	S.icount += cycles;
	c->slice_start = S.icount;
	const int32_t start = S.icount;

	if (S.halted) {
		/* a halted CPU only burns time so the rest of the machine keeps running */
		S.icount = 0;
		return start;
	}
	/* Between slices the machine only runs timers, audio and IRQ lines: RAM changes only through
	 * CPU writes (which mark the loop as touched) and IRQ lines are part of the compared state,
	 * so the loop seen in the last slice stays valid; its snapshot moves with the new cycles.
	 * Reset and state loads drop it (unsp_reset / unsp_idle_forget). */
	if (c->idle_valid)
		c->idle_snap.icount += cycles;
#ifdef VPTV_NO_TRACE
	run_loop(c, 0, c->idle_skip);
#else
	run_loop(c, c->trace != NULL, c->idle_skip && !c->trace);
#endif
	return start - S.icount;
}

#if UNSP_PUBLIC
int unsp_slice_elapsed(const UnspCpu *c)
{
	return c->slice_start - c->s.icount;
}
#endif
