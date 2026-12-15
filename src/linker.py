"""Citu linker (Phase 6): object files + static libraries -> executable (.cxe).

    python3 src/linker.py crt0.cobj prog.cobj build/lib/libcitu.clib -o prog.cxe --map prog.map

Steps, as in a Unix static linker:
 1. Input: every object file named is always linked. A library member is only
    linked if it defines a symbol that is still undefined; this repeats until
    nothing changes, so members may need each other (input.cobj pulls in
    panic.cobj). A program without input() never gets the input routines.
 2. Symbol resolution: one table of global symbols. Two modules defining the same
    global is an error ("multiple definition"), and so is a symbol nobody defines
    ("undefined reference"). Local symbols (labels, helpers like pn_puts, the
    variables v_SY001) stay private to their module, so two modules can use the
    same local name.
 3. Layout: all .text sections go one after another from 0x1000, then all
    .rodata, then all .bss, each module aligned to 4 bytes and each segment
    to 16. Page 0 stays unmapped, so a null address faults.
 4. Relocation: every R_ABS32 field gets the final address of its symbol + addend.
 5. Output: the executable (entry point _start, three segments, a crc32 and,
    unless stripped, the symbol table) and a link map listing what went where.
"""

import argparse
import struct
import sys
import zlib

from cvm import EXE_HEADER, EXE_MAGIC, EXE_VERSION, SEGMENT, R, W, X
from objfile import BSS, GLOBAL, R_ABS32, RODATA, TEXT, Library, read_any

BASE = 0x1000
SEG_NAMES = {TEXT: ".text", RODATA: ".rodata", BSS: ".bss"}
SEG_FLAGS = {TEXT: R | X, RODATA: R, BSS: R | W}


class LinkError(Exception):
    pass


def align(n, a):
    return (n + a - 1) // a * a


class Linker:
    def __init__(self, entry="_start"):
        self.entry = entry
        self.objects = []              # ObjectFile, in link order
        self.libraries = []            # (name, Library)
        self.why = []                  # (member, symbol, wanted by) for the map

    def add(self, item, name=None):
        if isinstance(item, Library):
            self.libraries.append((name or "library", item))
        else:
            self.objects.append(item)

    # 1 + 2: choose the modules and resolve symbols
    def resolve(self):
        defined = {}                               # name -> ObjectFile
        for obj in self.objects:
            self._define(obj, defined)
        taken = set()
        changed = True
        while changed:
            changed = False
            for obj, name in self._undefined(defined):
                for libname, lib in self.libraries:
                    idx = lib.index()
                    if name in idx and (libname, idx[name]) not in taken:
                        member = lib.members[idx[name]]
                        taken.add((libname, idx[name]))
                        self.objects.append(member)
                        self._define(member, defined)
                        self.why.append((member.name, name, obj.name))
                        changed = True
                        break
                if changed:
                    break
        missing = list(self._undefined(defined))
        if missing:
            obj, name = missing[0]
            raise LinkError(f"undefined reference to '{name}' (used in {obj.name})")
        if self.entry not in defined:
            raise LinkError(f"entry symbol '{self.entry}' is not defined (is crt0 linked?)")
        self.defined = defined

    def _define(self, obj, defined):
        for name in obj.defined_globals():
            if name in defined:
                raise LinkError(f"multiple definition of '{name}' (in {defined[name].name} and {obj.name})")
            defined[name] = obj

    def _undefined(self, defined):
        for obj in self.objects:
            for name in obj.undefined():
                if name not in defined:
                    yield obj, name

    # 3: layout
    def layout(self):
        self.base = {}                             # (object index, section) -> address
        self.segments = {}
        addr = BASE
        for sec in (TEXT, RODATA, BSS):
            start = addr = align(addr, 16)
            for i, obj in enumerate(self.objects):
                addr = align(addr, 4)
                self.base[(i, sec)] = addr
                addr += obj.size(sec)
            self.segments[sec] = (start, addr - start)
        self.address = {}                          # global name -> address
        for i, obj in enumerate(self.objects):
            for s in obj.symbols:
                if s.defined and s.binding == GLOBAL:
                    self.address[s.name] = self.base[(i, s.section)] + s.value

    def symbol_address(self, i, sym):
        if sym.defined:
            return self.base[(i, sym.section)] + sym.value
        return self.address[sym.name]

    # 4: relocation, building the segment images
    def relocate(self):
        images = {TEXT: bytearray(), RODATA: bytearray()}
        self.applied = 0
        for sec in (TEXT, RODATA):
            start, size = self.segments[sec]
            img = images[sec] = bytearray(size)
            for i, obj in enumerate(self.objects):
                at = self.base[(i, sec)] - start
                img[at:at + obj.size(sec)] = obj.data(sec)
        for i, obj in enumerate(self.objects):
            for r in obj.relocations:
                if r.type != R_ABS32:
                    raise LinkError(f"{obj.name}: unknown relocation type {r.type}")
                value = self.symbol_address(i, obj.symbols[r.symbol]) + r.addend
                where = self.base[(i, r.section)] - self.segments[r.section][0] + r.offset
                struct.pack_into("<I", images[r.section], where, value & 0xFFFFFFFF)
                self.applied += 1
        return images

    # 5: the executable
    def link(self, strip=False):
        self.resolve()
        self.layout()
        images = self.relocate()
        body = bytearray()
        for sec in (TEXT, RODATA, BSS):
            start, size = self.segments[sec]
            data = images.get(sec, b"")
            body += SEGMENT.pack(SEG_FLAGS[sec], start, len(data), size)
            body += data
        if not strip:
            syms = sorted((a, n) for n, a in self.address.items())
            body += struct.pack("<I", len(syms))
            for a, n in syms:
                body += struct.pack("<IB", a, len(n.encode())) + n.encode()
        header = EXE_HEADER.pack(EXE_MAGIC, EXE_VERSION, 3, self.address[self.entry], zlib.crc32(body), 0)
        return bytes(header + body)

    def map_text(self, output="a.cxe"):
        out = [f"Link map for {output}", "", "Modules (link order):"]
        for obj in self.objects:
            out.append(f"  {obj.name}")
        if self.why:
            out += ["", "Library members pulled in:"]
            out += [f"  {m:<34} for {sym}  (needed by {by})" for m, sym, by in self.why]
        out += ["", "Memory map:", f"  {'segment':<9} {'start':>8} {'end':>8} {'size':>6}  flags"]
        for sec in (TEXT, RODATA, BSS):
            start, size = self.segments[sec]
            flags = "".join(c for c, f in (("R", R), ("W", W), ("X", X)) if SEG_FLAGS[sec] & f)
            out.append(f"  {SEG_NAMES[sec]:<9} 0x{start:06x} 0x{start + size:06x} {size:>6}  {flags}")
            for i, obj in enumerate(self.objects):
                if obj.size(sec):
                    out.append(f"      0x{self.base[(i, sec)]:06x} {obj.size(sec):>6}  {obj.name}")
        out += ["", "Global symbols:"]
        out += [f"  0x{a:06x}  {n:<22} {self.defined[n].name}" for n, a in sorted(self.address.items(), key=lambda x: x[1])]
        out += ["", f"Entry point: {self.entry} = 0x{self.address[self.entry]:06x}",
                f"Relocations applied: {self.applied}"]
        return "\n".join(out) + "\n"


def link_files(paths, output, map_path=None, strip=False):
    linker = Linker()
    for p in paths:
        linker.add(read_any(p), p)
    data = linker.link(strip)
    with open(output, "wb") as f:
        f.write(data)
    if map_path:
        with open(map_path, "w", encoding="utf-8") as f:
            f.write(linker.map_text(output))
    return linker


def main(argv=None):
    ap = argparse.ArgumentParser(description="Citu linker: .cobj / .clib files -> .cxe executable")
    ap.add_argument("inputs", nargs="+", help="object files and libraries, in link order")
    ap.add_argument("-o", dest="output", default="a.cxe")
    ap.add_argument("--map", help="write a link map")
    ap.add_argument("--strip", action="store_true", help="leave the symbol table out")
    args = ap.parse_args(argv)
    try:
        link_files(args.inputs, args.output, args.map, args.strip)
    except LinkError as e:
        print(f"citu-ld: error: {e}", file=sys.stderr)
        return 1
    print(f"wrote {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

