"""Phase 4 (part 1) tests: code generation into ir.json."""

import json
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "src"))

from codegen import CodegenError, generate, listing, verify  # noqa: E402
from lexer import tokenize  # noqa: E402
from parser import parse  # noqa: E402
from semantic import analyze  # noqa: E402

EXAMPLES = os.path.join(ROOT, "examples")
CLI = os.path.join(ROOT, "src", "citu.py")


def compile_src(src):
    ast, analyzer = analyze(parse(tokenize(src)))
    return generate(ast, analyzer.symbols)


def code_of(body):
    return compile_src("main() {\n" + body + "\n}")[0]


def ops(body):
    return [i["op"] for i in code_of(body)]


def simulate(code, inputs=(), limit=10000):
    """Test-only reference run of the generated code, used to check that
    the instructions mean what the program says. (The real VM is part 2.)"""
    inputs = list(inputs)
    stack, env, out, pc, steps = [], {}, [], 0, 0
    binary = {
        "ADD": lambda a, b: a + b, "SUB": lambda a, b: a - b, "MUL": lambda a, b: a * b,
        "DIV": lambda a, b: int(a / b), "MOD": lambda a, b: a - b * int(a / b),
        "LT": lambda a, b: a < b, "LE": lambda a, b: a <= b, "GT": lambda a, b: a > b,
        "GE": lambda a, b: a >= b, "EQ": lambda a, b: a == b, "NE": lambda a, b: a != b,
    }
    while True:
        steps += 1
        if steps > limit:
            raise AssertionError("program did not stop")
        ins = code[pc]
        op = ins["op"]
        pc += 1
        if op == "HALT":
            return out
        if op == "DECL":
            env[ins["symbol"]] = False if ins["datatype"] == "bool" else 0
        elif op == "INPUT":
            env[ins["symbol"]] = inputs.pop(0)
        elif op in ("PUSH_INT", "PUSH_BOOL"):
            stack.append(ins["value"])
        elif op == "LOAD":
            stack.append(env[ins["symbol"]])
        elif op in binary:
            b, a = stack.pop(), stack.pop()
            stack.append(binary[op](a, b))
        elif op == "NEG":
            stack.append(-stack.pop())
        elif op == "NOT":
            stack.append(not stack.pop())
        elif op == "PRINT":
            v = stack.pop()
            out.append(("true" if v else "false") if ins["datatype"] == "bool" else str(v))
        elif op == "PRINT_STR":
            out.append(ins["text"])
        elif op == "INC":
            env[ins["symbol"]] += 1
        elif op == "DEC":
            env[ins["symbol"]] -= 1
        elif op == "JUMP":
            pc = ins["target"]
        elif op == "JUMP_IF_FALSE":
            if not stack.pop():
                pc = ins["target"]
        else:
            raise AssertionError("unknown op " + op)


def run(body, inputs=()):
    return simulate(code_of(body), inputs)


def run_example(name, inputs):
    with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
        return simulate(compile_src(f.read())[0], inputs)


class InstructionTests(unittest.TestCase):
    def test_declarations_and_input(self):
        code = code_of("int a; bool b; input(a); input(b);")
        self.assertEqual([(i["op"], i["symbol"], i["datatype"]) for i in code[:4]],
                         [("DECL", "SY001", "int"), ("DECL", "SY002", "bool"),
                          ("INPUT", "SY001", "int"), ("INPUT", "SY002", "bool")])

    def test_program_ends_with_halt(self):
        self.assertEqual(ops(""), ["HALT"])
        self.assertEqual(ops("int a;")[-1], "HALT")

    def test_pc_matches_position(self):
        code = code_of("int n; jab tak (n > 0) { n--; }")
        self.assertEqual([i["pc"] for i in code], list(range(len(code))))

    def test_postfix_order_for_expression(self):
        self.assertEqual(ops("int a; print(a + 2 * 3);"),
                         ["DECL", "LOAD", "PUSH_INT", "PUSH_INT", "MUL", "ADD", "PRINT", "HALT"])

    def test_left_associative_subtraction(self):
        self.assertEqual(ops("print(10 - 4 - 3);"),
                         ["PUSH_INT", "PUSH_INT", "SUB", "PUSH_INT", "SUB", "PRINT", "HALT"])

    def test_all_binary_operators(self):
        for src, op in [("1 + 2", "ADD"), ("1 - 2", "SUB"), ("1 * 2", "MUL"), ("1 / 2", "DIV"), ("1 % 2", "MOD"),
                        ("1 < 2", "LT"), ("1 <= 2", "LE"), ("1 > 2", "GT"), ("1 >= 2", "GE"),
                        ("1 == 2", "EQ"), ("1 != 2", "NE")]:
            with self.subTest(src=src):
                self.assertEqual(ops(f"print({src});")[2], op)

    def test_unary_operators(self):
        self.assertEqual(ops("print(-5);")[:2], ["PUSH_INT", "NEG"])
        self.assertEqual(ops("print(!true);")[:2], ["PUSH_BOOL", "NOT"])

    def test_print_string_and_print_type(self):
        code = code_of('bool f; print("Hi\\n"); print(f);')
        self.assertEqual((code[1]["op"], code[1]["text"]), ("PRINT_STR", "Hi\n"))
        self.assertEqual((code[3]["op"], code[3]["datatype"]), ("PRINT", "bool"))

    def test_updates(self):
        code = code_of("int n; n++; n--;")
        self.assertEqual([(i["op"], i["symbol"]) for i in code[1:3]], [("INC", "SY001"), ("DEC", "SY001")])

    def test_shadowed_variables_use_their_own_symbols(self):
        code = code_of("int a; { bool a; print(a); } print(a);")
        loads = [i["symbol"] for i in code if i["op"] == "LOAD"]
        self.assertEqual(loads, ["SY002", "SY001"])

    def test_source_lines_kept(self):
        code = code_of("int a;\n\nprint(a);")
        self.assertEqual([i["line"] for i in code[:3]], [2, 4, 4])


class ControlFlowTests(unittest.TestCase):
    def test_if_without_else_jumps_past_block(self):
        code = code_of('agar (true) { print("x"); }')
        self.assertEqual([i["op"] for i in code], ["PUSH_BOOL", "JUMP_IF_FALSE", "PRINT_STR", "HALT"])
        self.assertEqual(code[1]["target"], 3)

    def test_if_else_targets(self):
        code = code_of('agar (true) { print("a"); } magar { print("b"); }')
        jf, jmp = code[1], code[3]
        self.assertEqual((jf["op"], jf["target"]), ("JUMP_IF_FALSE", 4))
        self.assertEqual((jmp["op"], jmp["target"]), ("JUMP", 5))

    def test_while_jumps_back_to_condition(self):
        code = code_of("int n; jab tak (n > 0) { n--; }")
        back = [i for i in code if i["op"] == "JUMP"][0]
        exit_ = [i for i in code if i["op"] == "JUMP_IF_FALSE"][0]
        self.assertEqual(back["target"], 1)
        self.assertEqual(exit_["target"], back["pc"] + 1)

    def test_and_is_short_circuit(self):
        self.assertEqual(run('int n; input(n); agar (n != 0 && 100 / n > 10) { print("big"); } magar { print("small"); }', [0]),
                         ["small"])

    def test_or_is_short_circuit(self):
        code = code_of("int n; print(true || 1 / n > 0);")
        self.assertIn("DIV", [i["op"] for i in code])
        self.assertEqual(simulate(code), ["true"])

    def test_nested_loops_and_ifs(self):
        # Citu has no assignment, so each inner count comes from input.
        body = '''int i; input(i);
        jab tak (i > 0) {
            int j; input(j);
            jab tak (j > 0) { agar (j % 2 == 0) { print(j); } j--; }
            i--;
        }'''
        self.assertEqual(run(body, [2, 4, 3]), ["4", "2", "2"])


class BehaviourTests(unittest.TestCase):
    def test_arithmetic_and_precedence(self):
        self.assertEqual(run("print(2 + 3 * 4); print((2 + 3) * 4); print(17 % 5); print(-7 / 2);"),
                         ["14", "20", "2", "-3"])

    def test_comparisons_and_logic(self):
        self.assertEqual(run("print(3 <= 3); print(2 > 5 || !false); print(1 == 1 && 2 != 2);"),
                         ["true", "true", "false"])

    def test_example_basic_io(self):
        self.assertEqual(run_example("01_basic_io.citu", [14, 87]), ["Age:", "14", "Marks:", "87"])

    def test_example_eligibility(self):
        self.assertEqual(run_example("02_eligibility.citu", [20, True]), ["Eligible"])
        self.assertEqual(run_example("02_eligibility.citu", [20, False]), ["Not eligible"])
        self.assertEqual(run_example("02_eligibility.citu", [16, True]), ["Not eligible"])

    def test_example_countdown(self):
        self.assertEqual(run_example("03_even_odd_countdown.citu", [3]),
                         ["Odd", "3", "Even", "2", "Odd", "1", "Finished"])

    def test_example_scopes(self):
        self.assertEqual(run_example("04_scopes.citu", [2, True, False]),
                         ["Inner count is false", "20", "10"])

    def test_example_short_circuit(self):
        self.assertEqual(run_example("05_short_circuit.citu", [0]), ["Small share or no one"])
        self.assertEqual(run_example("05_short_circuit.citu", [2]), ["Big share", "4", "1"])


class VerifierTests(unittest.TestCase):
    def test_examples_verify_and_report_stack_size(self):
        for name in sorted(f for f in os.listdir(EXAMPLES) if f.endswith(".citu")):
            with self.subTest(name=name):
                with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
                    code, depth = compile_src(f.read())
                self.assertGreaterEqual(depth, 1)
                self.assertEqual(verify(code), depth)

    def test_bad_jump_rejected(self):
        code = code_of("agar (true) { }")
        code[1]["target"] = 99
        with self.assertRaises(CodegenError):
            verify(code)

    def test_stack_underflow_rejected(self):
        bad = [{"pc": 0, "op": "ADD", "line": 1}, {"pc": 1, "op": "HALT", "line": 1}]
        with self.assertRaises(CodegenError):
            verify(bad)

    def test_value_left_on_stack_rejected(self):
        bad = [{"pc": 0, "op": "PUSH_INT", "line": 1, "value": 1}, {"pc": 1, "op": "HALT", "line": 1}]
        with self.assertRaises(CodegenError):
            verify(bad)


class CliTests(unittest.TestCase):
    def test_cli_writes_ir_json(self):
        out = tempfile.mkdtemp()
        proc = subprocess.run([sys.executable, CLI, os.path.join(EXAMPLES, "03_even_odd_countdown.citu"),
                               "--out", out, "-O1"], capture_output=True, text=True)   # Phase 4 output (v1)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        with open(os.path.join(out, "03_even_odd_countdown", "ir.json"), encoding="utf-8") as f:
            ir = json.load(f)
        self.assertEqual(ir["format"], "citu-vm-v1")
        self.assertEqual(ir["source"], "03_even_odd_countdown.citu")
        self.assertEqual(ir["variables"], [{"symbol_id": "SY001", "name": "number", "datatype": "int"}])
        self.assertEqual(ir["instructions"][-1]["op"], "HALT")
        self.assertTrue(all({"pc", "op", "line"} <= set(i) for i in ir["instructions"]))

    def test_cli_show_ir_and_check_only(self):
        out = tempfile.mkdtemp()
        src = os.path.join(EXAMPLES, "01_basic_io.citu")
        proc = subprocess.run([sys.executable, CLI, src, "--out", out, "--show-ir"], capture_output=True, text=True)
        self.assertIn("PRINT_STR", proc.stdout)
        self.assertIn("HALT", proc.stdout)
        proc = subprocess.run([sys.executable, CLI, src, "--out", out, "--check-only"], capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(sorted(os.listdir(os.path.join(out, "01_basic_io"))),
                         ["ast.json", "symbols.json", "tokens.json"])

    def test_listing_format(self):
        text = listing(code_of('print("a\\tb"); agar (true) { }'))
        self.assertIn('PRINT_STR     "a\\tb"', text)
        self.assertIn("JUMP_IF_FALSE -> 3", text)


if __name__ == "__main__":
    unittest.main()
