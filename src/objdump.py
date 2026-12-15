"""Show what is inside Citu binaries (Phase 6), like objdump / nm.

    python3 src/objdump.py build/02_eligibility/02_eligibility.cobj    sections, symbols, relocations, code
    python3 src/objdump.py build/lib/libcitu.clib                      library index and members
    python3 src/objdump.py build/02_eligibility/02_eligibility.cxe     segments and linked code
"""

import struct
import sys

from cvm import BY_CODE, EXE_MAGIC, Image, size_of
from objfile import LIB_MAGIC, SECTIONS, TEXT, ObjectFile, Library

SEC_NAME = {0: "UND", 1: ".text", 2: ".rodata", 3: ".bss"}


def disassemble(code, base=0, labels=None, relocs=None):
    """Lines 'address: bytes  MNEMONIC operand' for CVM machine code."""
    labels, relocs = labels or {}, relocs or {}
    out, pc = [], 0
    while pc < len(code):
        op = code[pc]
        if op not in BY_CODE:
            out.append(f"  {base + pc:06x}:  {op:02x}{'':<26}.byte 0x{op:02x}")
            pc += 1
            continue
        name, kinds = BY_CODE[op]
        n = size_of(kinds)
        if base + pc in labels:
            out.append(f"{labels[base + pc]}:")
        args, at = [], pc + 1
        for k in kinds:
            if k == "b":
                args.append(str(code[at]))
                at += 1
                continue
            (v,) = struct.unpack_from("<i", code, at)
            if at in relocs:
                args.append(f"{v}  <- {relocs[at]}")
            elif k == "a" and (v & 0xFFFFFFFF) in labels:
                args.append(f"0x{v & 0xFFFFFFFF:x} <{labels[v & 0xFFFFFFFF]}>")
            else:
                args.append(f"0x{v & 0xFFFFFFFF:x}" if k == "a" else str(v))
            at += 4
        raw = " ".join(f"{b:02x}" for b in code[pc:pc + n])
        out.append(f"  {base + pc:06x}:  {raw:<28}{name:<7} {', '.join(args)}".rstrip())
        pc += n
    return out


def dump_object(obj):
    out = [f"{obj.name}: Citu object file", "", "Sections:"]
    for i, name in enumerate(SECTIONS, 1):
        out.append(f"  {name:<8} size {obj.size(i):>5}")
    out += ["", "Symbols:", f"  {'value':>8}  {'section':<8} {'bind':<7} name"]
    for s in obj.symbols:
        out.append(f"  {s.value:08x}  {SEC_NAME[s.section]:<8} {'GLOBAL' if s.binding else 'local':<7} {s.name}")
    out += ["", "Relocations:", f"  {'offset':>8}  {'section':<8} type     symbol"]
    for r in obj.relocations:
        add = f" {r.addend:+d}" if r.addend else ""
        out.append(f"  {r.offset:08x}  {SEC_NAME[r.section]:<8} R_ABS32  {obj.symbols[r.symbol].name}{add}")
    labels = {s.value: s.name for s in obj.symbols if s.section == TEXT}
    relocs = {r.offset: obj.symbols[r.symbol].name + (f"{r.addend:+d}" if r.addend else "")
              for r in obj.relocations if r.section == TEXT}
    out += ["", "Disassembly of .text (addresses start at 0 until the module is linked):"]
    out += disassemble(obj.text, 0, labels, relocs)
    return out


def dump_library(lib, name):
    out = [f"{name}: Citu static library, {len(lib.members)} members", "", "Index (symbol -> member):"]
    for sym, i in sorted(lib.index().items()):
        out.append(f"  {sym:<22} {getattr(lib.members[i], 'member', lib.members[i].name)}")
    for m in lib.members:
        out += ["", "-" * 60] + dump_object(m)
    return out


def dump_executable(img, name):
    out = [f"{name}: Citu executable, entry 0x{img.entry:x}", "", "Segments:"]
    for flags, vaddr, data, memsz in img.segments:
        f = "".join(c for c, b in (("R", 1), ("W", 2), ("X", 4)) if flags & b)
        out.append(f"  0x{vaddr:06x}-0x{vaddr + memsz:06x}  {f:<3} file {len(data):>5} memory {memsz:>5}")
    out += ["", "Symbols:" if img.symbols else "Symbols: none (stripped)"]
    out += [f"  0x{a:06x}  {n}" for a, n in img.symbols]
    flags, vaddr, data, _ = img.segments[0]
    out += ["", "Disassembly of the code segment:"]
    out += disassemble(data, vaddr, {a: n for a, n in img.symbols})
    return out


def dump(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] == LIB_MAGIC:
        return dump_library(Library.from_bytes(data, path), path)
    if data[:8] == EXE_MAGIC:
        return dump_executable(Image(data), path)
    return dump_object(ObjectFile.from_bytes(data, path))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("usage: objdump.py file.cobj|file.clib|file.cxe", file=sys.stderr)
        sys.exit(2)
    print("\n".join(dump(sys.argv[1])))
