"""Phase 6 tests: emitter, assembler, object files, libraries, linker, loader and the machine.

The main check is end to end: for every example, every optimization level and
many inputs, the linked executable running on the CVM prints exactly what the
Phase 5 reference run of the IR prints."""

import os
import random
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "src"))
sys.path.insert(0, HERE)

import cvm  # noqa: E402
import toolchain  # noqa: E402
import vm_reference  # noqa: E402
from assembler import AsmError, assemble  # noqa: E402
from emitter import emit  # noqa: E402
from lexer import tokenize  # noqa: E402
from linker import Linker, LinkError  # noqa: E402
from objfile import BSS, GLOBAL, TEXT, Library, ObjectFile  # noqa: E402
from parser import parse  # noqa: E402
from pipeline import compile_ir  # noqa: E402
from semantic import analyze  # noqa: E402

EXAMPLES = os.path.join(ROOT, "examples")
CLI = os.path.join(ROOT, "src", "citu.py")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def compile_source(source, level=3):
    ast, an = analyze(parse(tokenize(source)))
    code, _, _ = compile_ir(ast, an.symbols, level)
    return code, [{"symbol_id": s.symbol_id, "name": s.name} for s in an.symbols]


def build(source, level=3, **kw):
    code, variables = compile_source(source, level)
    out = os.path.join(tempfile.mkdtemp(), "build", "prog")
    os.makedirs(out)
    return toolchain.build_executable(code, variables, out, "prog", **kw), code


def run_src(source, inputs="", level=3):
    built, _ = build(source, level)
    return toolchain.run_executable(built["exe"], inputs, 500000)


def wrap_main(body, decls=""):
    return "main()\n{\n" + decls + body + "\n}\n"


def link_asm(*sources, libs=()):
    ln = Linker()
    crt0 = "        .text\n        .global _start\n_start: CALL main\n        PUSH 0\n        SYS 0\n"
    ln.add(assemble(crt0, "crt0.cobj"))
    for i, s in enumerate(sources):
        ln.add(assemble(s, f"m{i}.cobj"))
    for lib in libs:
        ln.add(lib, "lib")
    return ln, ln.link()


class EmitterTests(unittest.TestCase):
    def test_every_ir_instruction_has_a_translation(self):
        code, variables = compile_source(read(os.path.join(EXAMPLES, "08_optimizer2.citu")))
        text = emit(code, "08", variables)
        self.assertIn("main:", text)
        from cvm import OPCODES
        for line in text.split(".rodata")[0].splitlines()[4:]:
            word = line.split(";")[0].split()
            if word and not word[0].endswith(":"):
                self.assertIn(word[0], OPCODES, line)        # only real CVM instructions remain

    def test_strings_are_shared_and_escaped(self):
        code, v = compile_source(wrap_main('print("a\\"b\\\\c");\nprint("a\\"b\\\\c");\nprint("é");'))
        text = emit(code, "s", v)
        self.assertEqual(text.count(".asciz"), 2)
        self.assertIn('.asciz "a\\"b\\\\c"', text)
        self.assertIn('.asciz "\\xc3\\xa9"', text)

    def test_variables_go_to_bss_with_their_names(self):
        code, v = compile_source(wrap_main("input(age);\nprint(age);", "int age;\n"))
        text = emit(code, "v", v)
        self.assertIn("v_SY001: .space 4", text)
        self.assertIn("; age", text)


class AssemblerTests(unittest.TestCase):
    def test_labels_symbols_and_relocations(self):
        obj = assemble("""
        .text
        .global main
main:   LOAD x
        JMP main
        CALL helper
        .rodata
msg:    .asciz "hi"
        .bss
x:      .space 4
""", "t")
        syms = {s.name: s for s in obj.symbols}
        self.assertEqual((syms["main"].section, syms["main"].binding), (TEXT, GLOBAL))
        self.assertEqual((syms["x"].section, syms["x"].binding), (BSS, 0))
        self.assertFalse(syms["helper"].defined)                 # undefined -> extern
        self.assertEqual(len(obj.relocations), 3)
        self.assertEqual(len(obj.text), 15)
        self.assertEqual(bytes(obj.rodata), b"hi\x00")
        self.assertEqual(obj.bss_size, 4)

    def test_char_and_hex_operands(self):
        obj = assemble("PUSH 'A'\nPUSH 0x10\nPUSH -1\n")
        self.assertEqual(struct.unpack_from("<i", obj.text, 1)[0], 65)
        self.assertEqual(struct.unpack_from("<i", obj.text, 6)[0], 16)
        self.assertEqual(struct.unpack_from("<i", obj.text, 11)[0], -1)

    def test_errors(self):
        cases = {
            "FOO 1": "unknown instruction",
            "a:\na: RET": "defined twice",
            ".global nowhere\nRET": "never defined",
            "PUSH 4294967296": "32 bits",
            ".rodata\nRET": "outside .text",
            "PUSH": "takes 1 operand",
            "SYS x": "needs a number",
            ".text\n.asciz \"x\"": "must be in .rodata",
        }
        for src, message in cases.items():
            with self.subTest(src=src):
                with self.assertRaises(AsmError) as cm:
                    assemble(src)
                self.assertIn(message, cm.exception.message)
                self.assertEqual(cm.exception.stage, "assembler")

    def test_comment_inside_string_is_kept(self):
        obj = assemble('.rodata\ns: .asciz "a;b"   ; comment\n')
        self.assertEqual(bytes(obj.rodata), b"a;b\x00")


class FormatTests(unittest.TestCase):
    def test_object_round_trip(self):
        built, _ = build(read(os.path.join(EXAMPLES, "02_eligibility.citu")))
        obj = built["object"]
        again = ObjectFile.from_bytes(obj.to_bytes())
        self.assertEqual(again.to_bytes(), obj.to_bytes())
        self.assertEqual([s.name for s in again.symbols], [s.name for s in obj.symbols])

    def test_library_round_trip_and_index(self):
        _, lib_path = toolchain.build_runtime(os.path.join(tempfile.mkdtemp(), "lib"))
        with open(lib_path, "rb") as f:
            lib = Library.from_bytes(f.read(), "libcitu.clib")
        self.assertEqual([m.member for m in lib.members], ["print.cobj", "input.cobj", "panic.cobj"])
        self.assertEqual(lib.index()["__citu_read_bool"], 1)
        self.assertEqual(Library.from_bytes(lib.to_bytes()).to_bytes(), lib.to_bytes())

    def test_bad_magic_is_refused(self):
        with self.assertRaises(Exception):
            ObjectFile.from_bytes(b"NOTANOBJ" + bytes(40))
        with self.assertRaises(cvm.LoadError):
            cvm.Image(b"CITUOBJ\x00" + bytes(40))


class LinkerTests(unittest.TestCase):
    def test_only_needed_library_members_are_linked(self):
        built, _ = build(wrap_main('print("hello");'))
        names = [o.name for o in built["linker"].objects]
        self.assertIn("libcitu.clib(print.cobj)", names)
        self.assertNotIn("libcitu.clib(input.cobj)", names)
        self.assertNotIn("libcitu.clib(panic.cobj)", names)

    def test_members_can_pull_in_other_members(self):
        built, _ = build(wrap_main("input(n);\nprint(n);", "int n;\n"))
        why = {sym: by for _, sym, by in built["linker"].why}
        self.assertEqual(why["__citu_panic"], "libcitu.clib(input.cobj)")

    def test_relocated_operands_point_at_the_final_addresses(self):
        built, _ = build(wrap_main("n++;\nprint(n);", "int n;\n"), level=0)
        ln = built["linker"]
        img = cvm.Image(built["exe"])
        bss_start = ln.segments[BSS][0]
        main = img.symbols[[n for _, n in img.symbols].index("main")][0]
        code = img.segments[0][2]
        # main starts with DECL n: PUSH 0 / STORE <address of n>, and n is prog.cobj's first .bss word
        self.assertEqual(code[main - 0x1000 + 5], 0x03)
        self.assertEqual(struct.unpack_from("<I", code, main - 0x1000 + 6)[0], bss_start)

    def test_undefined_reference(self):
        with self.assertRaises(LinkError) as cm:
            link_asm(".global main\nmain: CALL missing\nRET\n")
        self.assertIn("undefined reference to 'missing'", str(cm.exception))

    def test_multiple_definition(self):
        with self.assertRaises(LinkError) as cm:
            link_asm(".global main\nmain: RET\n", ".global main\nmain: RET\n")
        self.assertIn("multiple definition of 'main'", str(cm.exception))

    def test_local_names_do_not_clash(self):
        a = ".global main\n.extern two\nmain: CALL loop\nCALL two\nRET\nloop: PUSH 'a'\nSYS 1\nRET\n"
        b = ".global two\ntwo: CALL loop\nRET\nloop: PUSH 'b'\nSYS 1\nRET\n"
        _, exe = link_asm(a, b)
        self.assertEqual(cvm.run_bytes(exe)[1], "ab")

    def test_missing_entry_point(self):
        ln = Linker()
        ln.add(assemble(".global main\nmain: RET\n", "m"))
        with self.assertRaises(LinkError) as cm:
            ln.link()
        self.assertIn("_start", str(cm.exception))

    def test_strip_removes_symbols_but_still_runs(self):
        built, _ = build(wrap_main('print("x");'), strip=True)
        self.assertEqual(cvm.Image(built["exe"]).symbols, [])
        self.assertEqual(toolchain.run_executable(built["exe"])[1], "x\n")


class MachineTests(unittest.TestCase):
    def test_damaged_executable_is_refused(self):
        built, _ = build(wrap_main('print("x");'))
        bad = bytearray(built["exe"])
        bad[-1] ^= 0xFF
        with self.assertRaises(cvm.LoadError) as cm:
            cvm.Image(bytes(bad))
        self.assertIn("checksum", str(cm.exception))

    def test_printing_ints(self):
        src = wrap_main("print(0);\nprint(-7);\nprint(2147483647);\nprint(-2147483647 - 1);\nprint(-(5 * 3));")
        self.assertEqual(run_src(src, level=0)[1].split(), ["0", "-7", "2147483647", "-2147483648", "-15"])

    def test_32_bit_wrap_and_truncating_division(self):
        src = wrap_main("input(a);\ninput(b);\nprint(a / b);\nprint(a % b);\nprint(a * 65536 * 65536);",
                        "int a;\nint b;\n")
        self.assertEqual(run_src(src, "-7 2")[1].split(), ["-3", "-1", "0"])

    def test_division_by_zero_is_a_runtime_error(self):
        src = wrap_main("input(a);\nprint(10 / a);", "int a;\n")
        status, out, err = run_src(src, "0")
        self.assertEqual(status, 1)
        self.assertIn("runtime error: division by zero (at main+", err)

    def test_input_forms(self):
        src = wrap_main("input(a);\ninput(b);\ninput(c);\ninput(d);\nprint(a + b);\nprint(c);\nprint(d);",
                        "int a;\nint b;\nbool c;\nbool d;\n")
        self.assertEqual(run_src(src, "  +5\n\t-12 true 0")[1].split(), ["-7", "true", "false"])
        self.assertEqual(run_src(src, "1 2 1 false")[1].split(), ["3", "true", "false"])

    def test_bad_input_stops_the_program(self):
        src = wrap_main("input(a);\ninput(c);\nprint(a);", "int a;\nbool c;\n")
        for text, message in (("12abc", "expected an int"), ("-", "expected an int"),
                              ("5 yes", "expected a bool"), ("5 truex", "expected a bool"), ("5", "no more input")):
            with self.subTest(text=text):
                status, out, err = run_src(src, text)
                self.assertEqual(status, 1)
                self.assertIn(f"runtime error: input: {message}", err)

    def test_write_to_code_faults(self):
        _, exe = link_asm(".global main\nmain: PUSH 7\nSTORE main\nRET\n")
        status, _, err = cvm.run_bytes(exe)
        self.assertEqual(status, 1)
        self.assertIn("segmentation fault", err)

    def test_null_read_faults(self):
        _, exe = link_asm(".global main\nmain: LOAD 0\nRET\n")
        self.assertIn("unmapped address 0x0", cvm.run_bytes(exe)[2])


def example_inputs(code, seed):
    """Input text and values for every INPUT, in program order."""
    rng = random.Random(seed)
    values = [rng.choice([True, False]) if ins["datatype"] == "bool" else rng.randint(-4, 12)
              for ins in code if ins["op"] == "INPUT"]
    text = " ".join(("true" if v else "false") if isinstance(v, bool) else str(v) for v in values)
    return values, text


class SameOutputTests(unittest.TestCase):
    """The executable prints exactly what the IR prints, at every level."""

    def test_examples_at_every_level(self):
        for name in sorted(f for f in os.listdir(EXAMPLES) if f.endswith(".citu")):
            source = read(os.path.join(EXAMPLES, name))
            for level in (0, 1, 2, 3):
                built, code = build(source, level)
                for seed in range(6):
                    values, text = example_inputs(code, seed)
                    with self.subTest(example=name, level=level, input=text):
                        expected = vm_reference.run(code, values)
                        status, out, err = toolchain.run_executable(built["exe"], text, 500000)
                        if expected == "division by zero":
                            self.assertEqual(status, 1)
                            self.assertIn("division by zero", err)
                        else:
                            self.assertEqual(status, 0, err)
                            self.assertEqual(out, "".join(line + "\n" for line in expected))


class CliTests(unittest.TestCase):
    def cli(self, *args, stdin=None):
        out = tempfile.mkdtemp()
        proc = subprocess.run([sys.executable, CLI, *args, "--out", out], capture_output=True, text=True,
                              input=stdin)
        return proc, out

    def test_run_writes_output_txt(self):
        inp = os.path.join(tempfile.mkdtemp(), "in.txt")
        with open(inp, "w") as f:
            f.write("3\n")
        proc, out = self.cli(os.path.join(EXAMPLES, "03_even_odd_countdown.citu"), "--run", "--input", inp)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        folder = os.path.join(out, "03_even_odd_countdown")
        with open(os.path.join(folder, "output.txt")) as f:
            self.assertEqual(f.read(), "Odd\n3\nEven\n2\nOdd\n1\nFinished\n")
        for ext in (".casm", ".cobj", ".cxe", ".map"):
            self.assertTrue(os.path.exists(os.path.join(folder, "03_even_odd_countdown" + ext)))
        self.assertIn("linked 5 modules (3 from libcitu.clib)", proc.stdout)

    def test_stop_after_assembly_or_object(self):
        proc, out = self.cli(os.path.join(EXAMPLES, "01_basic_io.citu"), "-S")
        files = os.listdir(os.path.join(out, "01_basic_io"))
        self.assertIn("01_basic_io.casm", files)
        self.assertNotIn("01_basic_io.cobj", files)
        proc, out = self.cli(os.path.join(EXAMPLES, "01_basic_io.citu"), "-c")
        files = os.listdir(os.path.join(out, "01_basic_io"))
        self.assertIn("01_basic_io.cobj", files)
        self.assertNotIn("01_basic_io.cxe", files)

    def test_runtime_error_exit_status(self):
        proc, _ = self.cli(os.path.join(EXAMPLES, "01_basic_io.citu"), "--run", stdin="5\n")
        self.assertEqual(proc.returncode, 1)
        self.assertIn("runtime error: input: no more input", proc.stderr)

    def test_standalone_executable_runs_by_itself(self):
        proc, out = self.cli(os.path.join(EXAMPLES, "02_eligibility.citu"), "--exe", "--standalone")
        path = os.path.join(out, "02_eligibility", "02_eligibility")
        self.assertTrue(os.access(path, os.X_OK))
        run = subprocess.run([sys.executable, path], input="30 true", capture_output=True, text=True)
        self.assertEqual(run.stdout, "Eligible\n")

    def test_linker_and_cvm_work_as_separate_tools(self):
        proc, out = self.cli(os.path.join(EXAMPLES, "09_executable.citu"), "-c")
        folder = os.path.join(out, "09_executable")
        crt0, lib = toolchain.build_runtime(os.path.join(out, "lib"))
        exe = os.path.join(folder, "manual.cxe")
        ld = subprocess.run([sys.executable, os.path.join(ROOT, "src", "linker.py"), crt0,
                             os.path.join(folder, "09_executable.cobj"), lib, "-o", exe], capture_output=True, text=True)
        self.assertEqual(ld.returncode, 0, ld.stderr)
        run = subprocess.run([sys.executable, os.path.join(ROOT, "src", "cvm.py"), exe], input="1 false",
                             capture_output=True, text=True)
        self.assertEqual(run.stdout.split()[-4:], ["-2000", "false", "true", "2147483647"])


if __name__ == "__main__":
    unittest.main()
