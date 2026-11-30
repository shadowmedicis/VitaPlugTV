#!/usr/bin/env python3
"""Minimal SunPlus u'nSP (ISA 1.0) assembler for VitaPlugTV test ROMs.

The encodings follow the decoder in src/emu/cpu/unsp/unsp.c (a port of MAME's
unsp core). It only covers what the synthetic test ROMs need; it is not a
replacement for SunPlus' tools.

Output: a raw ROM image of 16-bit little-endian words (the byte order of MAME
ROM_LOAD16_WORD_SWAP dumps), word address N at byte 2*N.

Syntax (one statement per line, ';' comments, case-insensitive mnemonics):
    label:
    .equ NAME, expr          .org expr          .dw expr[, expr...]
    .fill count, value       .incbin "file"     .font8 "TEXT CHARS"  (8x8 4bpp tiles)
    ld/add/adc/sub/sbc/cmp/xor/or/and/test/neg  rA, <operand>
    st rA, <mem operand>
      operand: #imm | rB | rB asr/lsl/lsr/rol/ror n | [imm] | [rB] | [rB++] | [rB--] | [++rB] | ds:[rB..] | [bp+imm6]
    jb/jnc/jae/jcs/jge/jl/jne/jnz/je/jz/jpl/jmi/jbe/ja/jle/jg/jvc/jvs/jmp label   (short: +-63 words)
    goto label (jmpf, 2 words)   call label   retf   reti   nop
    push rH-rL [, sp]   pop rL-rH [, sp]   int off|irq|fiq|irq,fiq
    mul rA, rB (signed*unsigned)   muls rA, rB (signed*signed)
"""
import re
import struct
import sys

REGS = {"sp": 0, "r1": 1, "r2": 2, "r3": 3, "r4": 4, "bp": 5, "sr": 6, "pc": 7}
ALU = {"add": 0, "adc": 1, "sub": 2, "sbc": 3, "cmp": 4, "neg": 6, "xor": 8, "ld": 9, "or": 10,
       "and": 11, "test": 12, "st": 13}
JCC = {"jb": 0, "jnc": 0, "jae": 1, "jcs": 1, "jge": 2, "jl": 3, "jne": 4, "jnz": 4, "je": 5, "jz": 5,
       "jpl": 6, "jmi": 7, "jbe": 8, "ja": 9, "jle": 10, "jg": 11, "jvc": 12, "jvs": 13, "jmp": 14}

# 8x8 font, 5x7 glyphs (original drawing for this project), '#' = ink
FONT = {
    " ": [], "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "6": ["00110", "01000", "10000", "11110", "10001", "10001", "01110"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
    "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
    "9": ["01110", "10001", "10001", "01111", "00001", "00010", "01100"],
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "C": ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    "D": ["11100", "10010", "10001", "10001", "10001", "10010", "11100"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "G": ["01110", "10001", "10000", "10111", "10001", "10001", "01111"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "I": ["01110", "00100", "00100", "00100", "00100", "00100", "01110"],
    "K": ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "Q": ["01110", "10001", "10001", "10001", "10101", "10010", "01101"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "W": ["10001", "10001", "10001", "10101", "10101", "10101", "01010"],
    "X": ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "Z": ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    ":": ["00000", "01100", "01100", "00000", "01100", "01100", "00000"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    ".": ["00000", "00000", "00000", "00000", "00000", "01100", "01100"],
    "/": ["00001", "00010", "00010", "00100", "01000", "01000", "10000"],
}


class AsmError(Exception):
    pass


class Assembler:
    def __init__(self):
        self.symbols = {}
        self.image = {}
        self.pc = 0
        self.passno = 1
        self.line = ""
        self.font_base = {}

    # ------------------------------------------------------------ helpers
    def ev(self, expr):
        expr = expr.strip()
        names = dict(self.symbols)
        def repl(mm):
            w = mm.group(0)
            if w in names:
                return str(names[w])
            if self.passno == 1:
                return "0"
            raise AsmError("undefined symbol %s" % w)
        e = re.sub(r"(?<![0-9xX])\b[A-Za-z_][A-Za-z0-9_]*\b", repl, expr)
        e = e.replace("$", "0x")
        try:
            return int(eval(e, {"__builtins__": {}}, {}))
        except Exception as ex:
            raise AsmError("bad expression '%s': %s" % (expr, ex))

    def emit(self, *words):
        for w in words:
            if self.passno == 2:
                if self.pc in self.image:
                    raise AsmError("overlap at %06x" % self.pc)
                self.image[self.pc] = w & 0xffff
            self.pc += 1

    @staticmethod
    def reg(s):
        s = s.strip().lower()
        if s not in REGS:
            raise AsmError("not a register: %s" % s)
        return REGS[s]

    # --------------------------------------------------------- operands
    def alu(self, op0, ra, operand):
        o = operand.strip()
        ol = o.lower()
        m = re.fullmatch(r"#(.+)", o)
        if m:
            if op0 == 13:
                raise AsmError("st needs a memory operand")
            v = self.ev(m.group(1)) & 0xffff
            if 0 <= v < 64 and not has_symbol(m.group(1)):
                return [(op0 << 12) | (ra << 9) | (1 << 6) | v]
            return [(op0 << 12) | (ra << 9) | (4 << 6) | (1 << 3) | ra, v]
        m = re.fullmatch(r"\[\s*bp\s*\+\s*(.+)\]", ol)
        if m:
            v = self.ev(m.group(1))
            if not 0 <= v < 64:
                raise AsmError("bp offset out of range")
            return [(op0 << 12) | (ra << 9) | (0 << 6) | v]
        m = re.fullmatch(r"(ds:)?\[\s*(\+\+)?\s*(sp|r1|r2|r3|r4|bp|sr|pc)\s*(\+\+|--)?\s*\]", ol)
        if m:
            ds, pre, rb, post = m.groups()
            mode = 3 if pre else {None: 0, "--": 1, "++": 2}[post]
            opn = (4 if ds else 0) | mode
            return [(op0 << 12) | (ra << 9) | (3 << 6) | (opn << 3) | REGS[rb]]
        m = re.fullmatch(r"\[(.+)\]", o)
        if m:
            v = self.ev(m.group(1)) & 0xffff
            if v < 64 and not has_symbol(m.group(1)):
                return [(op0 << 12) | (ra << 9) | (7 << 6) | v]
            return [(op0 << 12) | (ra << 9) | (4 << 6) | (2 << 3) | ra, v]
        m = re.fullmatch(r"(sp|r1|r2|r3|r4|bp|sr|pc)\s+(asr|lsl|lsr|rol|ror)\s+(\d)", ol)
        if m:
            rb, sh, n = REGS[m.group(1)], m.group(2), int(m.group(3))
            if not 1 <= n <= 4:
                raise AsmError("shift amount 1..4")
            if sh == "asr":
                op1, opn = 4, n + 3
            elif sh == "lsl":
                op1, opn = 5, n - 1
            elif sh == "lsr":
                op1, opn = 5, n + 3
            elif sh == "rol":
                op1, opn = 6, n - 1
            else:
                op1, opn = 6, n + 3
            return [(op0 << 12) | (ra << 9) | (op1 << 6) | (opn << 3) | rb]
        if ol in REGS:
            return [(op0 << 12) | (ra << 9) | (4 << 6) | (0 << 3) | REGS[ol]]
        raise AsmError("bad operand: %s" % operand)

    # -------------------------------------------------------- statement
    def statement(self, s):
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*):\s*(.*)$", s)
        if m:
            name = m.group(1)
            if self.passno == 1:
                if name in self.symbols:
                    raise AsmError("duplicate label %s" % name)
                self.symbols[name] = self.pc
            s = m.group(2).strip()
            if not s:
                return
        parts = s.split(None, 1)
        mn = parts[0].lower()
        args = parts[1] if len(parts) > 1 else ""

        if mn == ".equ":
            name, val = [x.strip() for x in args.split(",", 1)]
            self.symbols[name] = self.ev(val)
            return
        if mn == ".org":
            self.pc = self.ev(args)
            return
        if mn == ".dw":
            for a in split_args(args):
                self.emit(self.ev(a))
            return
        if mn == ".fill":
            n, v = [self.ev(x) for x in args.split(",")]
            for _ in range(n):
                self.emit(v)
            return
        if mn == ".pix":     # one row of 4bpp pixels as hex digits, 4 pixels per word
            text = re.fullmatch(r'"([0-9a-fA-F]+)"', args.strip()).group(1)
            if len(text) % 4:
                raise AsmError(".pix needs a multiple of 4 pixels")
            for k in range(0, len(text), 4):
                p = [int(c, 16) for c in text[k:k + 4]]
                self.emit(((p[0] << 4) | p[1]) | (((p[2] << 4) | p[3]) << 8))
            return
        if mn == ".str":     # string as tile indexes of the .font8 block (one char per word)
            text = re.fullmatch(r'"(.*)"', args.strip()).group(1)
            for ch in text:
                self.emit(self.font_base.get(ch, 0))
            self.emit(0xffff)
            return
        if mn == ".font8":  # one 8x8 4bpp tile per char, ink = color 15, tile 0 reserved blank
            text = re.fullmatch(r'"(.*)"', args.strip()).group(1)
            base_tile = self.ev("FONT_FIRST_TILE") if "FONT_FIRST_TILE" in self.symbols else 1
            for i, ch in enumerate(text):
                self.font_base[ch] = base_tile + i
                rows = FONT.get(ch.upper(), FONT[" "]) or ["00000"] * 7
                rows = ["00000000"] + [("0" + r + "00")[:8] for r in rows]
                for r in rows:
                    nib = [15 if c == "1" else 0 for c in r]
                    for k in range(0, 8, 4):
                        b0 = (nib[k] << 4) | nib[k + 1]
                        b1 = (nib[k + 2] << 4) | nib[k + 3]
                        self.emit(b0 | (b1 << 8))
            return

        if mn in ALU:
            if mn == "neg":
                ra, opr = [x.strip() for x in args.split(",", 1)]
                self.emit(*self.alu(6, self.reg(ra), opr))
                return
            ra, opr = [x.strip() for x in args.split(",", 1)]
            self.emit(*self.alu(ALU[mn], self.reg(ra), opr))
            return
        if mn in JCC:
            target = self.ev(args)
            off = target - (self.pc + 1)
            if self.passno == 2 and not -63 <= off <= 63:
                raise AsmError("short jump out of range (%d): use goto" % off)
            op1 = 0 if off >= 0 else 1
            self.emit((JCC[mn] << 12) | (7 << 9) | (op1 << 6) | (abs(off) & 0x3f))
            return
        if mn == "goto":
            t = self.ev(args)
            self.emit(0xfe80 | ((t >> 16) & 0x3f), t & 0xffff)
            return
        if mn == "call":
            t = self.ev(args)
            self.emit(0xf040 | ((t >> 16) & 0x3f), t & 0xffff)
            return
        if mn == "retf":
            self.emit(0x9a90)
            return
        if mn == "reti":
            self.emit(0x9a98)
            return
        if mn == "nop":
            self.emit(0xf165)
            return
        if mn == "int":
            a = args.replace(" ", "").lower()
            code = {"off": 0, "irq": 1, "fiq": 2, "irq,fiq": 3, "fiq,irq": 3}[a]
            self.emit(0xf140 | code)
            return
        if mn in ("push", "pop"):
            a = [x.strip() for x in args.split(",")]
            stack = self.reg(a[1].strip("[] ")) if len(a) > 1 else 0
            lo, hi = [self.reg(x) for x in a[0].split("-")] if "-" in a[0] else (self.reg(a[0]), self.reg(a[0]))
            n = hi - lo + 1
            if mn == "push":
                self.emit(0xd000 | (hi << 9) | (2 << 6) | (n << 3) | stack)
            else:
                self.emit(0x9000 | ((lo - 1) << 9) | (2 << 6) | (n << 3) | stack)
            return
        if mn in ("mul", "muls"):
            ra, rb = [self.reg(x) for x in args.split(",")]
            self.emit((0xf108 if mn == "muls" else 0xf008) | (ra << 9) | rb)
            return
        raise AsmError("unknown mnemonic %s" % mn)

    @staticmethod
    def expand(lines):
        """.rep N / .endr blocks (no nesting)"""
        out, i = [], 0
        while i < len(lines):
            s = lines[i].split(";", 1)[0].strip()
            if s.lower().startswith(".rep "):
                n = int(s.split(None, 1)[1], 0)
                j = i + 1
                body = []
                while lines[j].split(";", 1)[0].strip().lower() != ".endr":
                    body.append(lines[j])
                    j += 1
                for _ in range(n):
                    out.extend(body)
                i = j + 1
                continue
            out.append(lines[i])
            i += 1
        return out

    def assemble(self, text):
        lines = self.expand(text.splitlines())
        for self.passno in (1, 2):
            self.pc = 0
            for n, raw in enumerate(lines, 1):
                s = raw.split(";", 1)[0].strip()
                if not s:
                    continue
                try:
                    self.statement(s)
                except AsmError as e:
                    raise AsmError("line %d: %s\n  %s" % (n, e, raw))
        return self.image


def has_symbol(expr):
    """Symbolic operands always use the 16-bit form so that pass 1 and pass 2 agree on sizes."""
    return re.search(r"(?<![0-9xX])\b[A-Za-z_][A-Za-z0-9_]*\b", expr) is not None


def split_args(s):
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
            continue
        depth += ch == "("
        depth -= ch == ")"
        cur += ch
    if cur.strip():
        out.append(cur)
    return out


def main():
    if len(sys.argv) < 3:
        print("usage: unsp_asm.py input.s output.bin [size_words]", file=sys.stderr)
        sys.exit(2)
    src = open(sys.argv[1]).read()
    size = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0x10000
    asm = Assembler()
    try:
        image = asm.assemble(src)
    except AsmError as e:
        print("%s: %s" % (sys.argv[1], e), file=sys.stderr)
        sys.exit(1)
    words = [0] * size
    for a, w in image.items():
        if a >= size:
            print("address %06x beyond the image" % a, file=sys.stderr)
            sys.exit(1)
        words[a] = w
    with open(sys.argv[2], "wb") as f:
        f.write(struct.pack("<%dH" % size, *words))


if __name__ == "__main__":
    main()
