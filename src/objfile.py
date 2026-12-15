"""Citu object files (.cobj) and static libraries (.clib) (Phase 6).

An object file is one assembled module that is not yet runnable: its
addresses start at 0 in each section, it may use symbols that other modules
define, and it lists every place the linker still has to fill in.

.cobj layout (little-endian)
    header      magic "CITUOBJ\\0", version u16, symbol count u16, relocation count u16,
                string table size u32
    sections    3 x (size u32, flags u32) for .text, .rodata, .bss; then the .text and
                .rodata bytes (.bss has no bytes in the file: it is zero-filled when loaded)
    symbols     name offset u32, value u32 (offset in its section), section u8
                (0 = undefined, 1 .text, 2 .rodata, 3 .bss), binding u8 (0 local, 1 global)
    relocations section u8, type u8 (1 = R_ABS32), symbol u16, offset u32, addend i32
    strings     the symbol names, each ending in a 0 byte

R_ABS32: write the final absolute address of `symbol` + addend into the 4 bytes at
`offset` in `section`. Every address in CVM code (jumps, calls, variables and
strings) is absolute, so this one relocation type is enough.

.clib layout: magic "CITULIB\\0", version u16, member count u16, then an index
(count u32, then name + member number u16 for every global symbol a member
defines) and the members (name, size u32, the .cobj bytes). Names are a u8
length followed by UTF-8. The index lets the linker find the member that
defines a symbol without reading every member, like `ar` + `ranlib`.
"""

import struct

SECTIONS = (".text", ".rodata", ".bss")
TEXT, RODATA, BSS = 1, 2, 3
SEC_FLAGS = {TEXT: 1 | 4, RODATA: 1, BSS: 1 | 2 | 8}      # R=1 W=2 X=4 NOBITS=8
LOCAL, GLOBAL = 0, 1
R_ABS32 = 1

OBJ_MAGIC, LIB_MAGIC, VERSION = b"CITUOBJ\x00", b"CITULIB\x00", 1
OBJ_HEADER = struct.Struct("<8sHHHI")
SEC = struct.Struct("<II")
SYM = struct.Struct("<IIBB")
REL = struct.Struct("<BBHIi")


class FormatError(Exception):
    pass


class Symbol:
    def __init__(self, name, section=0, value=0, binding=LOCAL):
        self.name, self.section, self.value, self.binding = name, section, value, binding

    @property
    def defined(self):
        return self.section != 0

    def __repr__(self):
        return f"Symbol({self.name!r}, sec={self.section}, value={self.value}, bind={self.binding})"


class Relocation:
    def __init__(self, section, offset, symbol, addend=0, rtype=R_ABS32):
        self.section, self.offset, self.symbol, self.addend, self.type = section, offset, symbol, addend, rtype


class ObjectFile:
    """One module: section contents, symbols (index = position) and relocations."""

    def __init__(self, name="?"):
        self.name = name
        self.text = bytearray()
        self.rodata = bytearray()
        self.bss_size = 0
        self.symbols = []
        self.relocations = []

    def size(self, sec):
        return {TEXT: len(self.text), RODATA: len(self.rodata), BSS: self.bss_size}[sec]

    def data(self, sec):
        return {TEXT: self.text, RODATA: self.rodata}[sec]

    def defined_globals(self):
        return [s.name for s in self.symbols if s.binding == GLOBAL and s.defined]

    def undefined(self):
        return [s.name for s in self.symbols if not s.defined]

    # ---- binary form
    def to_bytes(self):
        strings, offsets = bytearray(), {}
        for s in self.symbols:
            if s.name not in offsets:
                offsets[s.name] = len(strings)
                strings += s.name.encode() + b"\x00"
        out = bytearray(OBJ_HEADER.pack(OBJ_MAGIC, VERSION, len(self.symbols), len(self.relocations), len(strings)))
        for sec in (TEXT, RODATA, BSS):
            out += SEC.pack(self.size(sec), SEC_FLAGS[sec])
        out += self.text + self.rodata
        for s in self.symbols:
            out += SYM.pack(offsets[s.name], s.value, s.section, s.binding)
        for r in self.relocations:
            out += REL.pack(r.section, r.type, r.symbol, r.offset, r.addend)
        return bytes(out + strings)

    @classmethod
    def from_bytes(cls, data, name="?"):
        if data[:8] != OBJ_MAGIC:
            raise FormatError(f"{name}: not a Citu object file")
        _, version, nsym, nrel, strsize = OBJ_HEADER.unpack_from(data)
        if version != VERSION:
            raise FormatError(f"{name}: unsupported object version {version}")
        obj, pos = cls(name), OBJ_HEADER.size
        sizes = []
        for _ in range(3):
            sizes.append(SEC.unpack_from(data, pos)[0])
            pos += SEC.size
        obj.text = bytearray(data[pos:pos + sizes[0]])
        pos += sizes[0]
        obj.rodata = bytearray(data[pos:pos + sizes[1]])
        pos += sizes[1]
        obj.bss_size = sizes[2]
        raw = []
        for _ in range(nsym):
            raw.append(SYM.unpack_from(data, pos))
            pos += SYM.size
        for _ in range(nrel):
            sec, rtype, sym, off, add = REL.unpack_from(data, pos)
            obj.relocations.append(Relocation(sec, off, sym, add, rtype))
            pos += REL.size
        strings = data[pos:pos + strsize]
        for off, value, sec, bind in raw:
            end = strings.index(b"\x00", off)
            obj.symbols.append(Symbol(strings[off:end].decode(), sec, value, bind))
        return obj


def _name(s):
    b = s.encode()
    return bytes([len(b)]) + b


def _read_name(data, pos):
    n = data[pos]
    return data[pos + 1:pos + 1 + n].decode(), pos + 1 + n


class Library:
    """A static library: named object files plus an index of the symbols they define."""

    def __init__(self, members=()):
        self.members = list(members)          # ObjectFile, with .name set

    def index(self):
        idx = {}
        for i, m in enumerate(self.members):
            for name in m.defined_globals():
                idx.setdefault(name, i)
        return idx

    def to_bytes(self):
        out = bytearray(LIB_MAGIC + struct.pack("<HH", VERSION, len(self.members)))
        idx = self.index()
        out += struct.pack("<I", len(idx))
        for name, i in sorted(idx.items()):
            out += _name(name) + struct.pack("<H", i)
        for m in self.members:
            body = m.to_bytes()
            out += _name(getattr(m, "member", m.name)) + struct.pack("<I", len(body)) + body
        return bytes(out)

    @classmethod
    def from_bytes(cls, data, name="?"):
        if data[:8] != LIB_MAGIC:
            raise FormatError(f"{name}: not a Citu library")
        version, count = struct.unpack_from("<HH", data, 8)
        if version != VERSION:
            raise FormatError(f"{name}: unsupported library version {version}")
        pos = 12
        (nidx,) = struct.unpack_from("<I", data, pos)
        pos += 4
        for _ in range(nidx):                 # the index is rebuilt from the members when needed
            _, pos = _read_name(data, pos)
            pos += 2
        lib = cls()
        for _ in range(count):
            mname, pos = _read_name(data, pos)
            (size,) = struct.unpack_from("<I", data, pos)
            pos += 4
            lib.members.append(ObjectFile.from_bytes(data[pos:pos + size], f"{name}({mname})"))
            lib.members[-1].member = mname
            pos += size
        return lib


def read_any(path):
    """An ObjectFile or a Library, by its magic number."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] == LIB_MAGIC:
        return Library.from_bytes(data, path)
    return ObjectFile.from_bytes(data, path)
