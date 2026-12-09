"""Phase 5 tests: Optimizer 1 (machine-independent) and Optimizer 2 (machine-dependent)."""

import json
import os
import random
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "src"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from codegen import verify  # noqa: E402
from lexer import tokenize  # noqa: E402
from optimizer1 import basic_blocks  # noqa: E402
from parser import parse  # noqa: E402
from pipeline import compile_ir  # noqa: E402
from semantic import analyze  # noqa: E402
from vm_reference import execute, run  # noqa: E402

EXAMPLES = os.path.join(ROOT, "examples")
CLI = os.path.join(ROOT, "src", "citu.py")


def levels(src):
    """{level: (code, max_stack, report)} for a whole program."""
    ast, analyzer = analyze(parse(tokenize(src)))
    return {lv: compile_ir(ast, analyzer.symbols, lv) for lv in (0, 1, 2, 3)}


def code_at(body, level):
    return levels("main() {\n" + body + "\n}")[level][0]


def ops(body, level):
    return [i["op"] for i in code_at(body, level)]


class ControlFlowGraphTests(unittest.TestCase):
    def test_blocks_and_successors(self):
        code = code_at("int n; input(n); jab tak (n > 0) { n--; } print(n);", 1)
        blocks, succ = basic_blocks(code)
        self.assertEqual(blocks[0][0], 0)
        loop = next(b for b, (first, _) in enumerate(blocks) if code[first]["op"] == "LOAD")
        last = blocks[loop][1]
        self.assertEqual(code[last]["op"], "JUMP_IF_FALSE")
        self.assertEqual(len(succ[loop]), 2)                       # exit the loop or run the body
        body = succ[loop][1]
        self.assertIn(loop, succ[body])                            # the back edge


class ConstantPropagationTests(unittest.TestCase):
    def test_updates_after_declaration_are_known(self):
        code = code_at("int i; i++; i++; print(i * 10);", 2)
        self.assertEqual([(i["op"], i.get("value")) for i in code], [("PUSH_INT", 20), ("PRINT", None), ("HALT", None)])

    def test_input_makes_a_variable_unknown(self):
        self.assertIn("LOAD", ops("int i; i++; input(i); print(i + 1);", 2))

    def test_paths_with_different_values_meet(self):
        # i is 0 on the first test of the loop and 1, 2, ... later: it must stay a variable
        code = code_at('int i; jab tak (i < 3) { print(i); i++; }', 2)
        self.assertIn("LOAD", [i["op"] for i in code])
        self.assertEqual(run(code), ["0", "1", "2"])

    def test_declaration_inside_a_loop_starts_again_at_zero(self):
        src = "int n; input(n); jab tak (n > 0) { int k; k++; print(k); n--; }"
        code = code_at(src, 2)
        self.assertEqual(run(code, [3]), ["1", "1", "1"])
        self.assertNotIn("INC", [i["op"] for i in code])           # k is always 1 there: the update is gone

    def test_bool_variable_and_branch_folding(self):
        self.assertEqual(ops('bool debug; agar (debug) { print("x"); } print("done");', 2), ["PRINT_STR", "HALT"])
        self.assertEqual(code_at('int a; a++; agar (a == 1) { print("one"); } magar { print("no"); }', 2)[0]["text"], "one")

    def test_division_by_a_variable_that_is_zero_still_fails(self):
        code = code_at("int z; print(10 / z);", 2)
        self.assertIn("DIV", [i["op"] for i in code])
        self.assertEqual(run(code), "division by zero")

    def test_identities_after_propagation(self):
        self.assertEqual(ops("int x; int k; input(x); print(x + k * 0);", 2), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])
        self.assertEqual(ops("int x; int k; input(x); print(k * 0 + x);", 3)[:4], ["DECL", "INPUT", "PRINT_VAR", "HALT"])


class DeadUpdateTests(unittest.TestCase):
    def test_update_that_is_never_read_is_removed(self):
        self.assertEqual(ops("int used; int x; input(x); used++; print(x);", 2), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])

    def test_update_read_later_is_kept(self):
        self.assertIn("INC", ops("int x; input(x); x++; print(x);", 2))

    def test_loop_counter_is_kept(self):
        code = code_at("int n; input(n); jab tak (n > 0) { n--; }", 2)
        self.assertIn("DEC", [i["op"] for i in code])
        self.assertEqual(run(code, [4]), [])

    def test_input_is_never_removed(self):
        self.assertEqual(ops("int x; input(x);", 3), ["DECL", "INPUT", "HALT"])


class SuperinstructionTests(unittest.TestCase):
    def test_immediate_operands(self):
        code = code_at("int x; input(x); print(x * 3 + 1);", 3)
        self.assertEqual([(i["op"], i.get("value")) for i in code[2:5]], [("LOAD", None), ("MUL_I", 3), ("ADD_I", 1)])

    def test_compare_and_branch(self):
        o = ops("int x; int y; input(x); input(y); agar (x < y) { print(x); }", 3)
        self.assertIn("JUMP_UNLESS", o)
        self.assertNotIn("JUMP_IF_FALSE", o)
        code = code_at("int n; input(n); jab tak (n > 0) { n--; }", 3)
        jump = next(i for i in code if i["op"] == "JUMP_UNLESS_I")
        self.assertEqual((jump["cmp"], jump["value"]), ("GT", 0))

    def test_not_then_branch(self):
        self.assertIn("JUMP_IF_TRUE", ops('bool b; input(b); agar (!b) { print("no"); }', 3))

    def test_print_variable_and_constant(self):
        self.assertEqual(ops("int x; input(x); print(x); print(7);", 3), ["DECL", "INPUT", "PRINT_VAR", "PRINT_STR", "HALT"])
        self.assertEqual(code_at("bool b; input(b); print(4 > 2);", 3)[2]["text"], "true")

    def test_runs_of_updates_are_merged(self):
        code = code_at("int x; input(x); x++; x++; x--; x++; print(x);", 3)
        add = next(i for i in code if i["op"] == "ADD_TO")
        self.assertEqual(add["amount"], 2)
        self.assertEqual(run(code, [5]), ["7"])
        self.assertNotIn("ADD_TO", ops("int x; input(x); x++; x--; print(x);", 3))

    def test_repeated_load_becomes_dup(self):
        code = code_at("int x; input(x); print(x * x);", 3)
        self.assertEqual([i["op"] for i in code[2:5]], ["LOAD", "DUP", "MUL"])
        self.assertEqual(run(code, [-6]), ["36"])


class OperandOrderTests(unittest.TestCase):
    def test_deeper_side_first_lowers_the_stack(self):
        lv = levels("main() { int a; int b; int c; input(a); input(b); input(c); print(a + b * c); }")
        self.assertEqual((lv[0][1], lv[3][1]), (3, 2))
        self.assertEqual(run(lv[3][0], [2, 3, 4]), ["14"])

    def test_comparisons_are_mirrored(self):
        lv = levels("main() { int a; int b; int c; input(a); input(b); input(c); agar (a < b * c) { print(1); } }")
        self.assertIn("GT", [i.get("cmp") for i in lv[3][0]])
        for inputs in ([1, 2, 3], [9, 2, 3], [6, 2, 3]):
            self.assertEqual(run(lv[3][0], inputs), run(lv[0][0], inputs))

    def test_short_circuit_is_never_reordered(self):
        lv = levels('main() { int n; input(n); agar (n != 0 && 100 / (n * n) > 1) { print("big"); } }')
        self.assertEqual(run(lv[3][0], [0]), [])                    # the division is still skipped


class SameBehaviourTests(unittest.TestCase):
    CASES = {
        "01_basic_io.citu": [[19, 88], [0, 0], [-4, 100]],
        "02_eligibility.citu": [[20, True], [20, False], [15, True], [18, True]],
        "03_even_odd_countdown.citu": [[0], [1], [5], [8]],
        "04_scopes.citu": [[3, True, False], [3, True, True], [2, False], [0, True]],
        "05_short_circuit.citu": [[0], [4], [20]],
        "06_optimizer.citu": [[5, True], [3, False], [0, True], [1001, True]],
        "07_optimizer1.citu": [[7], [0], [-5]],
        "08_optimizer2.citu": [[3, 4, 5, 10], [0, 0, 0, 0], [-2, 7, 3, 1]],
    }

    def test_examples_print_the_same_at_every_level(self):
        for name, input_sets in self.CASES.items():
            with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
                lv = levels(f.read())
            for level in (1, 2, 3):
                verify(lv[level][0])
                for inputs in input_sets:
                    with self.subTest(example=name, level=level, inputs=inputs):
                        self.assertEqual(run(lv[level][0], inputs), run(lv[0][0], inputs))

    def test_each_level_is_never_worse(self):
        for name, input_sets in self.CASES.items():
            with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
                lv = levels(f.read())
            executed = [sum(execute(lv[level][0], i)[1] for i in input_sets) for level in (0, 1, 2, 3)]
            with self.subTest(example=name):
                self.assertEqual(executed, sorted(executed, reverse=True))
                self.assertLessEqual(len(lv[3][0]), len(lv[0][0]))
                self.assertLessEqual(lv[3][1], lv[0][1])

    def test_random_programs_print_the_same(self):
        """400 random programs with known and unknown variables, ++ / --,
        nested agar / jab tak and declarations inside loops: -O2 and -O3 must
        print exactly what -O0 prints, never run more instructions and never
        need a deeper stack."""
        rng = random.Random(230235)

        def int_expr(d, names):
            if d == 0 or rng.random() < 0.3:
                return rng.choice(names + [str(rng.randint(0, 9)), "0", "1"])
            op = rng.choice(["+", "-", "*", "/", "%"])
            left, right = int_expr(d - 1, names), int_expr(d - 1, names)
            if op in ("/", "%") and right == "0":
                right = "1"                         # a constant 0 divisor is a semantic error
            return f"({left} {op} {right})"

        def bool_expr(d, names):
            if d == 0 or rng.random() < 0.25:
                return rng.choice(["b", "flag", "true", f"{int_expr(1, names)} < {int_expr(1, names)}"])
            kind = rng.choice(["&&", "||", "!", "cmp"])
            if kind == "!":
                return f"!({bool_expr(d - 1, names)})"
            if kind == "cmp":
                return f"{int_expr(d - 1, names)} {rng.choice(['<', '<=', '>', '>=', '==', '!='])} {int_expr(d - 1, names)}"
            return f"({bool_expr(d - 1, names)}) {kind} ({bool_expr(d - 1, names)})"

        def updates(var):
            return " ".join(f"{var}{rng.choice(['++', '--'])};" for _ in range(rng.randint(0, 3)))

        smaller = 0
        for _ in range(400):
            names = ["x", "y", "k", "m"]
            body = (f"int x; int y; int k; int m; bool b; bool flag; input(x); input(y); input(b);\n"
                    f"{updates('k')} {updates('m')}\n"
                    f"print({int_expr(3, names)});\nprint({bool_expr(2, names)});\n"
                    f'agar ({bool_expr(2, names)}) {{ {updates("k")} print(k); }} magar {{ print("else"); }}\n'
                    f"int i;\njab tak (i < 3) {{ int t; {updates('t')} print({int_expr(2, names + ['t', 'i'])}); i++; }}\n"
                    f"jab tak (x > 0 && {bool_expr(1, names)}) {{ {updates('m')} x--; }}\n"
                    f"print(m); print(\"end\");")
            lv = levels("main() {\n" + body + "\n}")
            for level in (2, 3):
                verify(lv[level][0])
            smaller += len(lv[3][0]) < len(lv[1][0])
            self.assertLessEqual(lv[3][1], lv[0][1], body)
            for inputs in ([3, 2, True], [0, 0, False], [5, -3, True]):
                base = run(lv[0][0], inputs)
                self.assertEqual(run(lv[2][0], inputs), base, body)
                self.assertEqual(run(lv[3][0], inputs), base, body)
                if base not in ("division by zero", "does not stop"):
                    self.assertLessEqual(execute(lv[3][0], inputs)[1], execute(lv[0][0], inputs)[1], body)
        self.assertGreater(smaller, 380)


class CliTests(unittest.TestCase):
    def compile(self, name, *flags):
        out = tempfile.mkdtemp()
        proc = subprocess.run([sys.executable, CLI, os.path.join(EXAMPLES, name), "--out", out, *flags],
                              capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        with open(os.path.join(out, os.path.splitext(name)[0], "ir.json"), encoding="utf-8") as f:
            return proc.stdout, json.load(f)

    def test_default_is_level_3_with_v2_code(self):
        stdout, ir = self.compile("08_optimizer2.citu", "--show-ir")
        self.assertEqual((ir["format"], ir["opt_level"]), ("citu-vm-v2", 3))
        self.assertIn("optimized: 44 -> 44 (Phase 4) -> 44 (Optimizer 1) -> 33 (Optimizer 2) instructions", stdout)
        self.assertIn("JUMP_UNLESS_I GT 0", stdout)
        report = ir["optimization"]
        self.assertEqual(report["sizes"], {"plain": 44, "phase4": 44, "optimizer1": 44, "optimizer2": 33})
        self.assertEqual(report["max_stack"], {"plain": 3, "final": 2})
        self.assertEqual(report["optimizer2"]["loads_to_dup"], 1)

    def test_level_2_stays_in_the_v1_instruction_set(self):
        stdout, ir = self.compile("07_optimizer1.citu", "-O2")
        self.assertEqual((ir["format"], ir["opt_level"]), ("citu-vm-v1", 2))
        self.assertEqual(ir["optimization"]["sizes"]["optimizer1"], 17)
        self.assertEqual(ir["optimization"]["optimizer1"]["dead_updates_removed"], 3)
        v1_ops = {"DECL", "INPUT", "PUSH_INT", "PUSH_BOOL", "LOAD", "ADD", "SUB", "MUL", "DIV", "MOD", "LT", "LE",
                  "GT", "GE", "EQ", "NE", "NEG", "NOT", "PRINT", "PRINT_STR", "INC", "DEC", "JUMP", "JUMP_IF_FALSE", "HALT"}
        self.assertTrue({i["op"] for i in ir["instructions"]} <= v1_ops)

    def test_no_opt_is_level_0(self):
        _, ir = self.compile("07_optimizer1.citu", "--no-opt")
        self.assertEqual((ir["opt_level"], ir["optimized"], len(ir["instructions"])), (0, False, 38))
        self.assertNotIn("optimization", ir)


if __name__ == "__main__":
    unittest.main()
