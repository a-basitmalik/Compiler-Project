"""Citu assembler (Phase 6): CVM assembly text (.casm) -> object file (.cobj).

The same assembler builds the compiled program (from emitter.py) and the
runtime library (runtime/*.casm), like `as` does for both C output and libc.

Syntax, one statement per line, ';' starts a comment:

    label:                      a symbol for the current position (local unless .global)
            .text / .rodata / .bss          switch section
            .global name[, name]            export a symbol to other modules
            .extern name[, name]            use a symbol another module defines
                                            (any undefined symbol is treated as extern, like gas)
            .asciz "text"                   bytes of the text and a 0 byte (\\n \\t \\" \\\\ \\xHH)
            .byte n[, n] / .word n|sym      data (.rodata only)
            .space n                        n zero bytes (.bss or .rodata)
            .align n                        pad to a multiple of n
            PUSH 5 / LOAD v_SY001 / ADDM count, -1 / SYS 1      instructions (see cvm.py)

An operand is a number (12, -3, 0x1F, 'A') or a symbol with an optional +/- offset.
Every symbol operand becomes an R_ABS32 relocation, because its address is only
known once the linker has placed all the modules.

Two passes: pass 1 gives every label its section and offset, pass 2 encodes the
bytes and records the relocations.
"""

import re
import struct

from cvm import OPCODES, size_of
from lexer import CituError
from objfile import BSS, GLOBAL, RODATA, TEXT, ObjectFile, Relocation, Symbol

NAME = r"[A-Za-z_.$][\w.$]*"
LABEL_RE = re.compile(rf"\s*({NAME})\s*:")
OPERAND_RE = re.compile(rf"^(?:(?P<num>-?(?:0x[0-9A-Fa-f]+|\d+))|'(?P<chr>\\?.)'|(?P<sym>{NAME})\s*(?:(?P<sign>[+-])\s*(?P<off>0x[0-9A-Fa-f]+|\d+))?)$")
SECTION_NAMES = {".text": TEXT, ".rodata": RODATA, ".bss": BSS}
ESC = {"n": 10, "t": 9, '"': 34, "\\": 92, "0": 0, "'": 39}


class AsmError(CituError):
    def __init__(self, message, line, column=1):
        super().__init__("assembler", message, line, column)


def strip_comment(line):
    """Drop a ';' comment that is not inside a string."""
    quote = False
    i = 0
    while i < len(line):
        c = line[i]
        if c == "\\" and quote:
            i += 2
            continue
        if c == '"':
            quote = not quote
        elif c == ";" and not quote:
            return line[:i]
        i += 1
    return line


def split_operands(text):
    """Split on commas outside strings."""
    parts, cur, quote, i = [], "", False, 0
    while i < len(text):
        c = text[i]
        if c == "\\" and quote:
            cur += text[i:i + 2]
            i += 2
            continue
        if c == '"':
            quote = not quote
        if c == "," and not quote:
            parts.append(cur.strip())
            cur = ""
        else:
            cur += c
        i += 1
    if cur.strip():
        parts.append(cur.strip())
    return parts


def parse_string(text, line):
    if len(text) < 2 or text[0] != '"' or text[-1] != '"':
        raise AsmError(f"expected a quoted string, got {text}", line)
    body, out, i = text[1:-1], bytearray(), 0
    while i < len(body):
        c = body[i]
        if c == "\\":
            nxt = body[i + 1:i + 2]
            if nxt == "x":
                out.append(int(body[i + 2:i + 4], 16))
                i += 4
                continue
            if nxt not in ESC:
                raise AsmError(f"unknown escape \\{nxt}", line)
            out.append(ESC[nxt])
            i += 2
        else:
            out += c.encode()
            i += 1
    return bytes(out)


class Assembler:
    def __init__(self, name="module"):
        self.obj = ObjectFile(name)
        self.symtab = {}                       # name -> index in obj.symbols

    def symbol(self, name):
        if name not in self.symtab:
            self.symtab[name] = len(self.obj.symbols)
            self.obj.symbols.append(Symbol(name))
        return self.obj.symbols[self.symtab[name]]

    def operand(self, text, line):
        """(value, symbol name or None)."""
        m = OPERAND_RE.match(text.strip())
        if not m:
            raise AsmError(f"bad operand '{text}'", line)
        if m.group("num"):
            return int(m.group("num"), 0), None
        if m.group("chr"):
            c = m.group("chr")
            return (ESC[c[1]] if c.startswith("\\") else ord(c)), None
        off = int(m.group("off"), 0) if m.group("off") else 0
        return (-off if m.group("sign") == "-" else off), m.group("sym")

    # ---- statements
    def statements(self, source):
        for no, raw in enumerate(source.splitlines(), 1):
            text = strip_comment(raw).rstrip()
            labels = []
            while True:
                m = LABEL_RE.match(text)
                if not m:
                    break
                labels.append(m.group(1))
                text = text[m.end():]
            text = text.strip()
            op, rest = (text.split(None, 1) + [""])[:2] if text else ("", "")
            yield no, labels, op, rest.strip()

    def assemble(self, source):
        stmts = list(self.statements(source))
        sizes = {TEXT: 0, RODATA: 0, BSS: 0}
        # pass 1: label positions
        sec = TEXT
        for no, labels, op, rest in stmts:
            for lab in labels:
                s = self.symbol(lab)
                if s.defined:
                    raise AsmError(f"label '{lab}' defined twice", no)
                s.section, s.value = sec, sizes[sec]
            if op in SECTION_NAMES:
                sec = SECTION_NAMES[op]
            elif op:
                sizes[sec] += self.size(op, rest, sec, sizes[sec], no)
        # pass 2: bytes and relocations
        sec, pos, exported = TEXT, {TEXT: 0, RODATA: 0, BSS: 0}, {}
        for no, labels, op, rest in stmts:
            if not op:
                continue
            if op in SECTION_NAMES:
                sec = SECTION_NAMES[op]
            elif op in (".global", ".extern"):
                for name in split_operands(rest):
                    if not re.fullmatch(NAME, name):
                        raise AsmError(f"bad symbol name '{name}'", no)
                    self.symbol(name).binding = GLOBAL
                    if op == ".global":
                        exported.setdefault(name, no)
            else:
                pos[sec] += self.emit(op, rest, sec, pos[sec], no)
        for name, no in exported.items():
            if not self.symbol(name).defined:
                raise AsmError(f".global '{name}' is never defined", no)
        for s in self.obj.symbols:
            if not s.defined:
                s.binding = GLOBAL                 # used but not defined here: extern
        self.obj.bss_size = pos[BSS]
        return self.obj

    def size(self, op, rest, sec, at, no):
        if op.startswith("."):
            args = split_operands(rest)
            if op == ".asciz":
                return len(parse_string(rest, no)) + 1
            if op == ".byte":
                return len(args)
            if op == ".word":
                return 4 * len(args)
            if op == ".space":
                return self.operand(rest, no)[0]
            if op == ".align":
                n = self.operand(rest, no)[0]
                return (-at) % n
            if op in (".global", ".extern"):
                return 0
            raise AsmError(f"unknown directive {op}", no)
        if op.upper() not in OPCODES:
            raise AsmError(f"unknown instruction '{op}'", no)
        if sec != TEXT:
            raise AsmError(f"instruction {op} outside .text", no)
        return size_of(OPCODES[op.upper()][1])

    def emit(self, op, rest, sec, at, no):
        if op.startswith("."):
            return self.directive(op, rest, sec, at, no)
        code, kinds = OPCODES[op.upper()]
        args = split_operands(rest)
        if len(args) != len(kinds):
            raise AsmError(f"{op.upper()} takes {len(kinds)} operand(s), got {len(args)}", no)
        out = bytearray([code])
        for kind, text in zip(kinds, args):
            value, sym = self.operand(text, no)
            if sym is not None:
                if kind == "b":
                    raise AsmError(f"{op.upper()} needs a number, not a symbol", no)
                self.reloc(TEXT, at + len(out), sym, value)
                value = 0
            out += self.pack(kind, value, no)
        self.obj.text += out
        return len(out)

    def directive(self, op, rest, sec, at, no):
        args = split_operands(rest)
        if op == ".space":
            n = self.operand(rest, no)[0]
            if sec == RODATA:
                self.obj.rodata += bytes(n)
            elif sec == TEXT:
                raise AsmError(".space is not allowed in .text", no)
            return n
        if op == ".align":
            n = (-at) % self.operand(rest, no)[0]
            if sec == RODATA:
                self.obj.rodata += bytes(n)
            elif sec == TEXT:
                self.obj.text += bytes(n)
            return n
        if sec != RODATA:
            raise AsmError(f"{op} data must be in .rodata", no)
        if op == ".asciz":
            data = parse_string(rest, no) + b"\x00"
        elif op == ".byte":
            data = bytes(self.operand(a, no)[0] & 0xFF for a in args)
        else:                                   # .word
            data = bytearray()
            for a in args:
                value, sym = self.operand(a, no)
                if sym is not None:
                    self.reloc(RODATA, at + len(data), sym, value)
                    value = 0
                data += self.pack("i", value, no)
        self.obj.rodata += data
        return len(data)

    def reloc(self, sec, offset, name, addend):
        self.symbol(name)
        self.obj.relocations.append(Relocation(sec, offset, self.symtab[name], addend))

    @staticmethod
    def pack(kind, value, no):
        if kind == "b":
            if not 0 <= value <= 255:
                raise AsmError(f"operand {value} does not fit in a byte", no)
            return bytes([value])
        lo, hi = (-2**31, 2**31) if kind == "i" else (0, 2**32)
        if not lo <= value < hi:
            raise AsmError(f"constant {value} does not fit in 32 bits (CVM ints are 32-bit)", no)
        return struct.pack("<I", value & 0xFFFFFFFF)


def assemble(source, name="module"):
    """Assemble CVM assembly text into an ObjectFile."""
    return Assembler(name).assemble(source)

