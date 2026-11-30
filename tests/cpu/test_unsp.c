/*  u'nSP interpreter unit tests: one test per opcode family, expected values derived
 *  from MAME's semantics (src/devices/cpu/unsp/unsp*.cpp, commit d2cacf08).
 *  Part of VitaPlugTV, GPL-3.0-or-later.
 */
#include "unsp.h"

#include <stdio.h>
#include <string.h>

static uint16_t mem[0x10000];
static int g_fail, g_pass;

static uint16_t rd(void *ctx, uint32_t a) { (void)ctx; return mem[a & 0xffff]; }
static void wr(void *ctx, uint32_t a, uint16_t d) { (void)ctx; mem[a & 0xffff] = d; }

#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define EQ(a, b, what) CHECK((uint32_t)(a) == (uint32_t)(b), "%s = %04x, expected %04x", what, (unsigned)(a), (unsigned)(b))

enum { SP = 0, R1, R2, R3, R4, BP, SR, PC };

/* encoders (same as tools/unsp_asm/unsp_asm.py) */
static uint16_t alu_imm6(int op0, int ra, int v) { return (uint16_t)((op0 << 12) | (ra << 9) | (1 << 6) | v); }
static uint16_t alu_imm16(int op0, int ra) { return (uint16_t)((op0 << 12) | (ra << 9) | (4 << 6) | (1 << 3) | ra); }
static inline uint16_t alu_reg(int op0, int ra, int rb) { return (uint16_t)((op0 << 12) | (ra << 9) | (4 << 6) | rb); }
static uint16_t alu_ind(int op0, int ra, int ds, int mode, int rb) { return (uint16_t)((op0 << 12) | (ra << 9) | (3 << 6) | (((ds << 2) | mode) << 3) | rb); }
static uint16_t alu_shift(int op0, int ra, int op1, int opn, int rb) { return (uint16_t)((op0 << 12) | (ra << 9) | (op1 << 6) | (opn << 3) | rb); }
static uint16_t jcc(int cond, int off) { return (uint16_t)((cond << 12) | (7 << 9) | ((off < 0 ? 1 : 0) << 6) | (off < 0 ? -off : off)); }
enum { ADD = 0, ADC = 1, SUB = 2, SBC = 3, CMP = 4, NEG = 6, XOR = 8, LD = 9, OR = 10, AND = 11, TEST = 12, ST = 13 };

static UnspCpu cpu;

static void boot(const uint16_t *prog, int n)
{
	memset(mem, 0, sizeof(mem));
	memcpy(&mem[0x0100], prog, (size_t)n * 2);
	mem[0xfff7] = 0x0100;
	unsp_init(&cpu, 10, NULL, rd, wr);
	unsp_reset(&cpu);
	cpu.s.r[SP] = 0x07ff;
}

/* runs exactly one instruction, returns its cycles */
static int step(void)
{
	cpu.s.icount = 0;
	return unsp_execute(&cpu, 1);
}

static void t_reset(void)
{
	const uint16_t p[] = { 0xf165 };
	boot(p, 1);
	EQ(cpu.s.r[PC], 0x0100, "PC after reset");
	EQ(cpu.s.fir_move, 1, "fir_move");
	EQ(cpu.s.pri, 8, "pri");
	EQ(cpu.s.enable_irq, 0, "irq enable");
	EQ(step(), 2, "nop cycles");
	EQ(cpu.s.r[PC], 0x0101, "PC after nop");
}

static void t_load_flags(void)
{
	const uint16_t p[] = { alu_imm6(LD, R1, 0), alu_imm16(LD, R2), 0x8001, alu_imm6(LD, BP, 5) };
	boot(p, 4);
	EQ(step(), 2, "ld imm6 cycles");
	EQ(cpu.s.r[R1], 0, "r1");
	CHECK(cpu.s.r[SR] & UNSP_Z, "Z after ld 0");
	EQ(step(), 4, "ld imm16 cycles");
	EQ(cpu.s.r[R2], 0x8001, "r2");
	CHECK(cpu.s.r[SR] & UNSP_N, "N after ld 0x8001");
	CHECK(!(cpu.s.r[SR] & UNSP_Z), "Z clear");
	step();
	EQ(cpu.s.r[BP], 5, "bp");
}

static void t_add_sub_flags(void)
{
	const uint16_t p[] = {
		alu_imm16(LD, R1), 0xffff, alu_imm6(ADD, R1, 1),          /* 0xffff + 1 */
		alu_imm6(LD, R2, 3), alu_imm6(CMP, R2, 5),                /* 3 cmp 5 */
		alu_imm6(LD, R3, 5), alu_imm6(CMP, R3, 3),                /* 5 cmp 3 */
		alu_imm16(LD, R4), 0xfffe, alu_imm6(CMP, R4, 3),          /* -2 cmp 3 */
		alu_imm6(LD, R1, 1), alu_imm6(SUB, R1, 2),                /* 1 - 2 */
		alu_imm6(ADC, R1, 0),                                     /* + carry(0) */
		alu_imm6(LD, R2, 10), alu_imm6(SBC, R2, 3),               /* 10 - 3 - !C */
	};
	boot(p, (int)(sizeof(p) / 2));
	step(); step();
	EQ(cpu.s.r[R1], 0, "0xffff+1");
	EQ(cpu.s.r[SR] & (UNSP_N | UNSP_Z | UNSP_S | UNSP_C), UNSP_Z | UNSP_C, "flags 0xffff+1");
	step(); step();
	EQ(cpu.s.r[R2], 3, "cmp leaves r2");
	EQ(cpu.s.r[SR] & (UNSP_N | UNSP_Z | UNSP_S | UNSP_C), UNSP_N | UNSP_S, "flags 3 cmp 5 (borrow, less)");
	step(); step();
	EQ(cpu.s.r[SR] & (UNSP_N | UNSP_Z | UNSP_S | UNSP_C), UNSP_C, "flags 5 cmp 3");
	step(); step(); step();
	EQ(cpu.s.r[SR] & (UNSP_S | UNSP_C), UNSP_S | UNSP_C, "flags -2 cmp 3 (signed less)");
	step(); step();
	EQ(cpu.s.r[R1], 0xffff, "1-2");
	EQ(cpu.s.r[SR] & UNSP_C, 0, "borrow -> C clear");
	step();
	EQ(cpu.s.r[R1], 0xffff, "adc with C=0");
	step(); step();
	EQ(cpu.s.r[R2], 6, "sbc 10-3 with C=0 subtracts one more");
}

static void t_logic(void)
{
	const uint16_t p[] = {
		alu_imm16(LD, R1), 0xf0f0, alu_imm16(AND, R1), 0x0ff0, alu_imm16(OR, R1), 0x0003,
		alu_imm16(XOR, R1), 0xffff, alu_imm16(TEST, R1), 0x0004, alu_imm6(NEG, R2, 1),
	};
	boot(p, (int)(sizeof(p) / 2));
	step(); step();
	EQ(cpu.s.r[R1], 0x00f0, "and");
	step();
	EQ(cpu.s.r[R1], 0x00f3, "or");
	step();
	EQ(cpu.s.r[R1], 0xff0c, "xor");
	step();
	EQ(cpu.s.r[R1], 0xff0c, "test does not write");
	CHECK(!(cpu.s.r[SR] & UNSP_Z), "test 4 -> nonzero");
	step();
	EQ(cpu.s.r[R2], 0xffff, "neg 1");
}

static void t_memory(void)
{
	const uint16_t p[] = {
		alu_imm16(LD, R1), 0x1234,
		(uint16_t)((ST << 12) | (R1 << 9) | (4 << 6) | (2 << 3) | R1), 0x0400,   /* st r1, [0x400] */
		alu_imm16(LD, R2), 0x0400,
		alu_ind(LD, R3, 0, 2, R2),                                              /* ld r3, [r2++] */
		alu_ind(ST, R3, 0, 3, R2),                                              /* st r3, [++r2] */
		(uint16_t)((LD << 12) | (R4 << 9) | (7 << 6) | 0x10),                   /* ld r4, [0x10] (direct6) */
		alu_imm16(LD, BP), 0x0400, (uint16_t)((LD << 12) | (R1 << 9) | (0 << 6) | 2), /* ld r1, [bp+2] */
	};
	boot(p, (int)(sizeof(p) / 2));
	mem[0x10] = 0xbeef;
	step(); step();
	EQ(mem[0x400], 0x1234, "st [imm16]");
	step(); step();
	EQ(cpu.s.r[R3], 0x1234, "ld [r2++]");
	EQ(cpu.s.r[R2], 0x0401, "post increment");
	step();
	EQ(cpu.s.r[R2], 0x0402, "pre increment");
	EQ(mem[0x402], 0x1234, "st [++r2]");
	step();
	EQ(cpu.s.r[R4], 0xbeef, "direct6");
	step(); step();
	EQ(cpu.s.r[R1], 0x1234, "[bp+imm6]");
}

static void t_ds_indirect(void)
{
	const uint16_t p[] = { alu_imm16(LD, R2), 0xffff, alu_ind(LD, R1, 1, 2, R2), alu_ind(LD, R3, 1, 0, R2) };
	boot(p, 4);
	cpu.s.r[SR] = 1 << 10;   /* DS = 1 */
	step();
	step();   /* ld r1, ds:[r2++] : reads 0x1ffff (masked to 16 bits in this test memory), r2 wraps, DS++ */
	EQ(cpu.s.r[R2], 0, "r2 wrap");
	EQ((cpu.s.r[SR] >> 10) & 0x3f, 2, "DS carry");
}

static void t_shifts(void)
{
	const uint16_t p[] = {
		alu_imm16(LD, R1), 0x8010,
		alu_shift(LD, R2, 4, 4 + 3, R1),   /* r2 = r1 asr 4 */
		alu_shift(LD, R3, 5, 3, R1),       /* r3 = r1 lsl 4 */
		alu_shift(LD, R4, 5, 4 + 3, R1),   /* r4 = r1 lsr 4 */
	};
	boot(p, (int)(sizeof(p) / 2));
	step(); step();
	EQ(cpu.s.r[R2], 0xf801, "asr 4 keeps the sign");
	EQ(cpu.s.sb, 0x0, "sb after asr");
	step();
	EQ(cpu.s.r[R3], 0x0100, "lsl 4");
	EQ(cpu.s.sb, 0x8, "sb gets the bits shifted out");
	step();
	EQ(cpu.s.r[R4], 0x0801, "lsr 4");
}

static void t_mul(void)
{
	const uint16_t p[] = {
		alu_imm16(LD, R1), 0xfffe, alu_imm6(LD, R2, 3),
		(uint16_t)(0xf108 | (R1 << 9) | R2),   /* mul.ss r1, r2 : -2 * 3 */
		(uint16_t)(0xf008 | (R1 << 9) | R2),   /* mul.us : r2 signed * r1 unsigned */
	};
	boot(p, (int)(sizeof(p) / 2));
	step(); step();
	EQ(step(), 12, "mul cycles");
	EQ(cpu.s.r[R3], 0xfffa, "mul ss low");
	EQ(cpu.s.r[R4], 0xffff, "mul ss high");
	step();
	EQ(cpu.s.r[R3], 0xfffa, "mul us low");
	EQ(cpu.s.r[R4], 0x0002, "mul us high (0xfffe unsigned * 3)");
}

static void t_branches(void)
{
	const uint16_t p[] = {
		alu_imm6(LD, R1, 1), alu_imm6(CMP, R1, 1),
		jcc(5, 2),                  /* je +2 (taken) */
		0xf165, 0xf165,
		jcc(4, 5),                  /* jne +5 (not taken) */
		jcc(14, -3),                /* jmp -3 -> back to the jne */
	};
	boot(p, (int)(sizeof(p) / 2));
	step(); step();
	EQ(step(), 4, "taken branch cycles");
	EQ(cpu.s.r[PC], 0x0105, "je target");
	EQ(step(), 2, "not taken cycles");
	EQ(cpu.s.r[PC], 0x0106, "fall through");
	step();
	EQ(cpu.s.r[PC], 0x0104, "jmp backwards");
}

static void t_call_push_pop(void)
{
	const uint16_t p[] = {
		0xf040, 0x0110,                         /* call 0x000110 */
		0xf165,
		[0x10] = 0x9a90,                        /* 0x110: retf */
	};
	boot(p, 0x11);
	EQ(step(), 9, "call cycles");
	EQ(cpu.s.r[PC], 0x0110, "call target");
	EQ(cpu.s.r[SP], 0x07fd, "two words pushed");
	EQ(mem[0x07ff], 0x0102, "return PC on the stack");
	step();
	EQ(cpu.s.r[PC], 0x0102, "retf");
	EQ(cpu.s.r[SP], 0x07ff, "stack restored");

	const uint16_t q[] = {
		alu_imm6(LD, R1, 11), alu_imm6(LD, R2, 22),
		(uint16_t)(0xd000 | (R2 << 9) | (2 << 6) | (2 << 3) | SP),   /* push r1-r2 */
		alu_imm6(LD, R1, 0), alu_imm6(LD, R2, 0),
		(uint16_t)(0x9000 | (0 << 9) | (2 << 6) | (2 << 3) | SP),    /* pop r1-r2 */
	};
	boot(q, (int)(sizeof(q) / 2));
	step(); step();
	EQ(step(), 8, "push 2 cycles");
	EQ(mem[0x07ff], 22, "push order (highest register first)");
	step(); step(); step();
	EQ(cpu.s.r[R1], 11, "pop r1");
	EQ(cpu.s.r[R2], 22, "pop r2");
}

static void t_interrupts(void)
{
	const uint16_t p[] = { 0xf141, 0xf165, 0xf165, [0x20] = 0x9a98 /* 0x120: reti */, [0x30] = 0x9a98 };
	boot(p, 0x31);
	mem[0xfff8] = 0x0120;   /* IRQ0 vector */
	mem[0xfff6] = 0x0130;   /* FIQ vector */
	unsp_set_line(&cpu, UNSP_IRQ0_LINE, 1);
	step();                  /* int irq, then the pending IRQ0 is taken */
	EQ(cpu.s.r[PC], 0x0120, "IRQ0 taken after int irq");
	EQ(cpu.s.r[SR], 0, "SR cleared in the handler");
	EQ(cpu.s.irq, 1, "in IRQ");
	unsp_set_line(&cpu, UNSP_IRQ0_LINE, 0);
	EQ(step(), 8, "reti cycles");
	EQ(cpu.s.r[PC], 0x0101, "reti returns");
	EQ(cpu.s.irq, 0, "irq flag cleared");

	cpu.s.enable_fiq = 1;
	unsp_set_line(&cpu, UNSP_IRQ1_LINE, 1);
	unsp_set_line(&cpu, UNSP_FIQ_LINE, 1);
	step();
	EQ(cpu.s.r[PC], 0x0130, "FIQ wins over IRQ");
	EQ(cpu.s.fiq, 1, "in FIQ");
}

static void t_halt(void)
{
	const uint16_t p[] = { 0xe000 };   /* register BITOP: ISA 1.2 only */
	boot(p, 1);
	step();
	EQ(cpu.s.halted, 1, "unimplemented opcode halts (MAME: fatalerror)");
	EQ(cpu.s.bad_op[0], 0xe000, "faulting opcode recorded");
	EQ(cpu.s.bad_pc, 0x0100, "faulting pc");
}

static void t_muls(void)
{
	/* muls.ss [r1],[r2],2 with fir_move: sum of products, then the first array shifts by one */
	const uint16_t p[] = { (uint16_t)(0xf180 | (R1 << 9) | (2 << 3) | R2) };
	boot(p, 1);
	cpu.s.r[R1] = 0x0400; cpu.s.r[R2] = 0x0500;
	mem[0x400] = 2; mem[0x401] = 3; mem[0x500] = 0xffff; mem[0x501] = 4;  /* 2*-1 + 3*4 = 10 */
	step();
	EQ(cpu.s.r[R3], 10, "muls result low");
	EQ(cpu.s.r[R4], 0, "muls result high");
	EQ(mem[0x401], 2, "fir_move shifted the source");
	EQ(cpu.s.r[R1], 0x0402, "r1 advanced");
}

int main(void)
{
	t_reset();
	t_load_flags();
	t_add_sub_flags();
	t_logic();
	t_memory();
	t_ds_indirect();
	t_shifts();
	t_mul();
	t_branches();
	t_call_push_pop();
	t_interrupts();
	t_halt();
	t_muls();
	printf("unsp: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
