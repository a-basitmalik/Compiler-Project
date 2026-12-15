"""CVM: the Citu Virtual Machine and executable loader (Phase 6).

This file is the target machine. The assembler, linker and objdump import the
instruction table from here, and the file has no imports from the rest of the
compiler, so it can be copied into a standalone executable (citu.py --standalone).

Machine
    * one flat byte memory, 32-bit little-endian words, addresses are absolute
    * page 0 (below 0x1000) is never mapped, so a null address faults
    * an operand stack for values and a separate call stack for return addresses
    * ints are 32-bit two's complement; DIV / MOD truncate toward zero and trap on 0
    * every instruction is 1 opcode byte, followed by its operand (if any)

    op    name    operand  stack            effect
    0x01  PUSH    i32      -- v             push the constant (or a relocated address)
    0x02  LOAD    a32      -- v             push the word at address a
    0x03  STORE   a32      v --             word at a = v
    0x04  LOADB   -        a -- b           push the byte at address a
    0x05  STOREB  -        a b --           byte at a = b
    0x06  DUP     -        v -- v v
    0x07  DROP    -        v --
    0x08  SWAP    -        a b -- b a
    0x10  ADD SUB MUL DIV MOD (0x10-0x14)    a b -- a?b
    0x15  NEG     -        a -- -a
    0x16  NOT     -        a -- (a == 0)
    0x18  LT LE GT GE EQ NE (0x18-0x1d)      a b -- 1/0
    0x20  JMP     a32                       pc = a
    0x21  JZ      a32      v --             jump when v == 0
    0x22  JNZ     a32      v --             jump when v != 0
    0x23  CALL    a32                       push the return address on the call stack, pc = a
    0x24  RET     -                         pc = popped return address
    0x25  ADDM    a32 i32                   word at a += i   (++, --, ADD_TO)
    0x30  SYS     u8                        0 exit(v)  1 putc(v)  2 getc -> c or -1  3 putc to stderr

Executable file (.cxe), written by linker.py
    header   magic "CITUEXE\\0", version u16, segment count u16, entry u32, crc32 u32, flags u32
    segments flags u32 (R=1 W=2 X=4), vaddr u32, file size u32, memory size u32, then the bytes
    symbols  (optional, removed by --strip) count u32, then address u32, length u8, name
The crc32 covers every byte after the header, so a damaged file is refused.
"""

import base64
import struct
import sys
import zlib

OPCODES = {  # name: (opcode, operand kinds)
    "PUSH": (0x01, "i"), "LOAD": (0x02, "a"), "STORE": (0x03, "a"), "LOADB": (0x04, ""),
    "STOREB": (0x05, ""), "DUP": (0x06, ""), "DROP": (0x07, ""), "SWAP": (0x08, ""),
    "ADD": (0x10, ""), "SUB": (0x11, ""), "MUL": (0x12, ""), "DIV": (0x13, ""), "MOD": (0x14, ""),
    "NEG": (0x15, ""), "NOT": (0x16, ""),
    "LT": (0x18, ""), "LE": (0x19, ""), "GT": (0x1A, ""), "GE": (0x1B, ""), "EQ": (0x1C, ""), "NE": (0x1D, ""),
    "JMP": (0x20, "a"), "JZ": (0x21, "a"), "JNZ": (0x22, "a"), "CALL": (0x23, "a"), "RET": (0x24, ""),
    "ADDM": (0x25, "ai"), "SYS": (0x30, "b"),
}
BY_CODE = {code: (name, kinds) for name, (code, kinds) in OPCODES.items()}
OPERAND_SIZE = {"i": 4, "a": 4, "b": 1}


def size_of(kinds):
    return 1 + sum(OPERAND_SIZE[k] for k in kinds)


EXE_MAGIC = b"CITUEXE\x00"
EXE_VERSION = 1
EXE_HEADER = struct.Struct("<8sHHIII")
SEGMENT = struct.Struct("<IIII")
R, W, X = 1, 2, 4
WORD = struct.Struct("<i")


def wrap(v):
    """Keep a value inside 32-bit two's complement."""
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class LoadError(Exception):
    pass


class Fault(Exception):
    """A run-time error raised by the machine itself (a trap)."""


class Image:
    """A loaded executable: entry point, segments and (optional) symbols."""

    def __init__(self, data):
        if len(data) < EXE_HEADER.size or data[:8] != EXE_MAGIC:
            raise LoadError("not a Citu executable (bad magic number)")
        magic, version, nseg, self.entry, crc, self.flags = EXE_HEADER.unpack_from(data)
        if version != EXE_VERSION:
            raise LoadError(f"unsupported executable version {version}")
        if zlib.crc32(data[EXE_HEADER.size:]) != crc:
            raise LoadError("checksum mismatch: the executable is damaged")
        pos = EXE_HEADER.size
        self.segments = []
        for _ in range(nseg):
            flags, vaddr, filesz, memsz = SEGMENT.unpack_from(data, pos)
            pos += SEGMENT.size
            self.segments.append((flags, vaddr, bytes(data[pos:pos + filesz]), memsz))
            pos += filesz
        self.symbols = []
        if pos < len(data):
            (count,) = struct.unpack_from("<I", data, pos)
            pos += 4
            for _ in range(count):
                addr, n = struct.unpack_from("<IB", data, pos)
                pos += 5
                self.symbols.append((addr, data[pos:pos + n].decode()))
                pos += n
            self.symbols.sort()

    def where(self, pc):
        """'main+0x14' for an address, when the executable still has symbols."""
        best = None
        for addr, name in self.symbols:
            if addr <= pc:
                best = (addr, name)
        return f"{best[1]}+0x{pc - best[0]:x}" if best else f"0x{pc:x}"


class Machine:
    def __init__(self, image, read=None, write=None, error=None):
        self.image = image
        top = max(v + m for _, v, _, m in image.segments)
        self.mem = bytearray(top)
        self.low = min(v for _, v, _, _ in image.segments)
        self.writable, self.code = [], []
        for flags, vaddr, data, memsz in image.segments:
            self.mem[vaddr:vaddr + len(data)] = data
            if flags & W:
                self.writable.append((vaddr, vaddr + memsz))
            if flags & X:
                self.code.append((vaddr, vaddr + memsz))
        self.read = read or (lambda: sys.stdin.buffer.read(1))
        self.write = write or (lambda b: (sys.stdout.buffer.write(b), sys.stdout.flush()))
        self.error = error or (lambda b: (sys.stderr.buffer.write(b), sys.stderr.flush()))
        self.steps = 0

    # memory access with protection checks
    def _check(self, a, n, writing):
        if writing:
            if not any(lo <= a and a + n <= hi for lo, hi in self.writable):
                raise Fault(f"segmentation fault: write to read-only or unmapped address 0x{a:x}")
        elif a < self.low or a + n > len(self.mem):
            raise Fault(f"segmentation fault: read from unmapped address 0x{a:x}")

    def load32(self, a):
        self._check(a, 4, False)
        return WORD.unpack_from(self.mem, a)[0]

    def store32(self, a, v):
        self._check(a, 4, True)
        WORD.pack_into(self.mem, a, wrap(v))

    def run(self, max_steps=None):
        """Run from the entry point. Returns the exit status."""
        mem, stack, calls = self.mem, [], []
        pc = self.image.entry
        unpack = struct.unpack_from
        while True:
            self.steps += 1
            if max_steps and self.steps > max_steps:
                raise Fault("step limit reached (the program does not stop)")
            if not any(lo <= pc < hi for lo, hi in self.code):
                raise Fault(f"segmentation fault: jump to non-code address 0x{pc:x}")
            op = mem[pc]
            if op not in BY_CODE:
                raise Fault(f"illegal instruction 0x{op:02x} at {self.image.where(pc)}")
            name, kinds = BY_CODE[op]
            at = pc
            arg = unpack("<i", mem, pc + 1)[0] if kinds and kinds[0] in "ai" else None
            pc += size_of(kinds)
            try:
                if name == "PUSH":
                    stack.append(arg)
                elif name == "LOAD":
                    stack.append(self.load32(arg))
                elif name == "STORE":
                    self.store32(arg, stack.pop())
                elif name == "LOADB":
                    a = stack.pop()
                    self._check(a, 1, False)
                    stack.append(mem[a])
                elif name == "STOREB":
                    b, a = stack.pop(), stack.pop()
                    self._check(a, 1, True)
                    mem[a] = b & 0xFF
                elif name == "DUP":
                    stack.append(stack[-1])
                elif name == "DROP":
                    stack.pop()
                elif name == "SWAP":
                    stack[-1], stack[-2] = stack[-2], stack[-1]
                elif 0x10 <= op <= 0x14 or 0x18 <= op <= 0x1D:
                    b, a = stack.pop(), stack.pop()
                    stack.append(self._binary(name, a, b))
                elif name == "NEG":
                    stack.append(wrap(-stack.pop()))
                elif name == "NOT":
                    stack.append(1 if stack.pop() == 0 else 0)
                elif name == "JMP":
                    pc = arg
                elif name == "JZ":
                    if stack.pop() == 0:
                        pc = arg
                elif name == "JNZ":
                    if stack.pop() != 0:
                        pc = arg
                elif name == "CALL":
                    if len(calls) >= 1024:
                        raise Fault("call stack overflow")
                    calls.append(pc)
                    pc = arg
                elif name == "RET":
                    if not calls:
                        raise Fault("RET with an empty call stack")
                    pc = calls.pop()
                elif name == "ADDM":
                    self.store32(arg, self.load32(arg) + unpack("<i", mem, at + 5)[0])
                elif name == "SYS":
                    n = mem[at + 1]
                    if n == 0:
                        return stack.pop() if stack else 0
                    if n == 1:
                        self.write(bytes([stack.pop() & 0xFF]))
                    elif n == 2:
                        c = self.read()
                        stack.append(c[0] if c else -1)
                    elif n == 3:
                        self.error(bytes([stack.pop() & 0xFF]))
                    else:
                        raise Fault(f"unknown system call {n}")
            except IndexError:
                raise Fault(f"operand stack underflow at {self.image.where(at)}") from None
            except Fault as e:
                if " at " not in str(e):
                    raise Fault(f"{e} (at {self.image.where(at)})") from None
                raise

    @staticmethod
    def _binary(name, a, b):
        if name in ("DIV", "MOD"):
            if b == 0:
                raise Fault("division by zero")
            q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)   # truncate toward zero
            return wrap(q) if name == "DIV" else wrap(a - b * q)
        if name == "ADD":
            return wrap(a + b)
        if name == "SUB":
            return wrap(a - b)
        if name == "MUL":
            return wrap(a * b)
        return int({"LT": a < b, "LE": a <= b, "GT": a > b, "GE": a >= b, "EQ": a == b, "NE": a != b}[name])


def run_bytes(data, inputs=None, max_steps=None):
    """Load and run an executable with a fixed input text.
    Returns (exit status, stdout text, stderr text)."""
    feed = iter((inputs or "").encode())
    out, err = bytearray(), bytearray()
    m = Machine(Image(data), read=lambda: _next_byte(feed), write=out.extend, error=err.extend)
    try:
        status = m.run(max_steps)
    except Fault as e:
        err.extend(f"runtime error: {e}\n".encode())
        status = 1
    return status, out.decode("utf-8", "replace"), err.decode("utf-8", "replace")


def _next_byte(feed):
    try:
        return bytes([next(feed)])
    except StopIteration:
        return b""


def main(argv=None, image_bytes=None):
    """python3 src/cvm.py program.cxe [--output output.txt]"""
    argv = sys.argv[1:] if argv is None else argv
    output = None
    if "--output" in argv:
        i = argv.index("--output")
        output = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    if image_bytes is None:
        if len(argv) != 1:
            print("usage: cvm.py program.cxe [--output output.txt]", file=sys.stderr)
            return 2
        with open(argv[0], "rb") as f:
            image_bytes = f.read()
    try:
        image = Image(image_bytes)
    except LoadError as e:
        print(f"cvm: cannot load: {e}", file=sys.stderr)
        return 126
    captured = bytearray()

    def write(b):
        captured.extend(b)
        sys.stdout.buffer.write(b)
        sys.stdout.flush()
    try:
        status = Machine(image, write=write).run()
    except Fault as e:
        sys.stdout.flush()
        print(f"runtime error: {e}", file=sys.stderr)
        status = 1
    if output:
        with open(output, "wb") as f:
            f.write(captured)
    return status


def main_embedded(encoded):
    """Entry point of a standalone executable: the image is embedded as base64."""
    return main(sys.argv[1:], base64.b64decode(encoded))


if __name__ == "__main__":
    sys.exit(main())
