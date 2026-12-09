"""Phase 4 (part 2) tests: slightly optimized code generation."""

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

from codegen import generate, verify  # noqa: E402
from lexer import tokenize  # noqa: E402
from optimizer import generate_optimized, peephole  # noqa: E402
from parser import parse  # noqa: E402
from semantic import analyze  # noqa: E402
from test_phase4 import simulate  # noqa: E402

EXAMPLES = os.path.join(ROOT, "examples")
CLI = os.path.join(ROOT, "src", "citu.py")


def both(src):
    """(plain code, optimized code, report) for a source program."""
    ast, analyzer = analyze(parse(tokenize(src)))
    plain, _ = generate(ast, analyzer.symbols)
    opt, _, report = generate_optimized(ast, analyzer.symbols)
    return plain, opt, report


def opt_of(body):
    return both("main() {\n" + body + "\n}")[1]


def ops(body):
    return [i["op"] for i in opt_of(body)]


def run(code, inputs=()):
    try:
        return simulate(code, inputs, limit=100000)
    except ZeroDivisionError:
        return "division by zero"
    except AssertionError:          # the simulator's step limit: an endless loop
        return "does not stop"


class ConstantFoldingTests(unittest.TestCase):
    def test_arithmetic_is_folded(self):
        code = opt_of("print(2 * 3 + 4);")
        self.assertEqual([(i["op"], i.get("value")) for i in code[:2]], [("PUSH_INT", 10), ("PRINT", None)])

    def test_division_and_modulo_truncate_toward_zero(self):
        self.assertEqual(opt_of("print(-7 / 2);")[0]["value"], -3)
        self.assertEqual(opt_of("print(-7 % 2);")[0]["value"], -1)

    def test_comparison_and_not_are_folded(self):
        code = opt_of("print(!(4 > 5));")
        self.assertEqual((code[0]["op"], code[0]["value"]), ("PUSH_BOOL", True))

    def test_division_by_folded_zero_is_kept(self):
        # 5 / (2 - 2) must still fail when the program runs
        code = opt_of("print(5 / (2 - 2));")
        self.assertIn("DIV", [i["op"] for i in code])
        self.assertEqual(run(code), "division by zero")

    def test_variables_are_not_folded(self):
        self.assertEqual(ops("int x; input(x); print(x + 1);"),
                         ["DECL", "INPUT", "LOAD", "PUSH_INT", "ADD", "PRINT", "HALT"])


class SimplificationTests(unittest.TestCase):
    def test_arithmetic_identities(self):
        for expr in ("x + 0", "0 + x", "x - 0", "x * 1", "1 * x", "x / 1", "- - x"):
            with self.subTest(expr=expr):
                self.assertEqual(ops(f"int x; input(x); print({expr});"),
                                 ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])

    def test_bool_comparisons_with_literals(self):
        self.assertEqual(ops("bool b; input(b); print(b == true);"), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])
        self.assertEqual(ops("bool b; input(b); print(b != false);"), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])
        self.assertEqual(ops("bool b; input(b); print(b == false);"), ["DECL", "INPUT", "LOAD", "NOT", "PRINT", "HALT"])
        self.assertEqual(ops("bool b; input(b); print(!!b);"), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])

    def test_logic_with_literals(self):
        self.assertEqual(ops("bool b; input(b); print(true && b);"), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])
        self.assertEqual(ops("bool b; input(b); print(b || false);"), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])
        self.assertEqual(ops("bool b; input(b); print(false && b);"), ["DECL", "INPUT", "PUSH_BOOL", "PRINT", "HALT"])

    def test_times_zero_is_left_alone(self):
        # x / y * 0 could still divide by zero, so it is not replaced by 0
        self.assertIn("DIV", ops("int x; int y; input(x); input(y); print(x / y * 0);"))


class ConstantBranchTests(unittest.TestCase):
    def test_if_true_keeps_only_then(self):
        self.assertEqual(ops('agar (1 < 2) { print("yes"); } magar { print("no"); }'), ["PRINT_STR", "HALT"])
        self.assertEqual(opt_of('agar (true) { print("yes"); } magar { print("no"); }')[0]["text"], "yes")

    def test_if_false_keeps_only_else(self):
        self.assertEqual(opt_of('agar (false) { print("yes"); } magar { print("no"); }')[0]["text"], "no")
        self.assertEqual(ops('agar (false) { print("yes"); }'), ["HALT"])

    def test_while_false_is_removed(self):
        self.assertEqual(ops('int n; input(n); jab tak (2 > 3) { n--; } print(n);'),
                         ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])

    def test_endless_loop_still_ends_with_halt(self):
        code = opt_of("int n; jab tak (true) { n++; }")
        self.assertEqual(code[-1]["op"], "HALT")
        self.assertEqual([i["op"] for i in code[:-1]], ["DECL", "INC", "JUMP"])
        verify(code)


class ConditionJumpTests(unittest.TestCase):
    def test_and_condition_uses_jumps_only(self):
        code = opt_of('int a; bool b; input(a); input(b); agar (a > 0 && b) { print("ok"); }')
        o = [i["op"] for i in code]
        self.assertNotIn("PUSH_BOOL", o)
        self.assertEqual(o.count("JUMP_IF_FALSE"), 2)
        end = len(code) - 1
        self.assertTrue(all(i["target"] == end for i in code if i["op"] == "JUMP_IF_FALSE"))

    def test_or_condition_jumps_into_body(self):
        code = opt_of('bool a; bool b; input(a); input(b); agar (a || b) { print("ok"); }')
        o = [i["op"] for i in code]
        self.assertNotIn("PUSH_BOOL", o)
        jump = next(i for i in code if i["op"] == "JUMP")
        self.assertEqual(code[jump["target"]]["op"], "PRINT_STR")

    def test_short_circuit_order_is_kept(self):
        plain, opt, _ = both('main() { int n; input(n); agar (n != 0 && 100 / n > 10) { print("big"); } }')
        for n in (0, 5, 50):
            self.assertEqual(run(opt, [n]), run(plain, [n]))
        self.assertEqual(run(opt, [0]), [])

    def test_bool_values_still_use_short_circuit_code(self):
        # outside a condition, && still has to leave a bool on the stack
        self.assertIn("PUSH_BOOL", ops("bool a; bool b; input(a); input(b); print(a && b);"))


class PeepholeTests(unittest.TestCase):
    def report(self):
        return {"jumps_threaded": 0, "jumps_removed": 0, "unreachable_removed": 0, "unused_decl_removed": 0}

    def test_jump_threading(self):
        code = [{"pc": 0, "op": "JUMP", "line": 1, "target": 2},
                {"pc": 1, "op": "PRINT_STR", "line": 1, "text": "x"},
                {"pc": 2, "op": "JUMP", "line": 1, "target": 4},
                {"pc": 3, "op": "PRINT_STR", "line": 1, "text": "y"},
                {"pc": 4, "op": "HALT", "line": 1}]
        stats = self.report()
        out = peephole(code, stats)
        self.assertEqual([i["op"] for i in out], ["HALT"])
        self.assertGreaterEqual(stats["jumps_threaded"], 1)
        self.assertEqual(stats["unreachable_removed"], 3)

    def test_jump_to_next_removed_and_targets_renumbered(self):
        code = [{"pc": 0, "op": "PUSH_BOOL", "line": 1, "value": True},
                {"pc": 1, "op": "JUMP_IF_FALSE", "line": 1, "target": 3},
                {"pc": 2, "op": "JUMP", "line": 1, "target": 3},
                {"pc": 3, "op": "PRINT_STR", "line": 1, "text": "a"},
                {"pc": 4, "op": "HALT", "line": 1}]
        stats = self.report()
        out = peephole(code, stats)
        self.assertEqual([i["op"] for i in out], ["PUSH_BOOL", "JUMP_IF_FALSE", "PRINT_STR", "HALT"])
        self.assertEqual(out[1]["target"], 2)
        self.assertEqual([i["pc"] for i in out], [0, 1, 2, 3])
        verify(out)

    def test_unused_declaration_removed(self):
        self.assertEqual(ops('int unused; int x; input(x); print(x);'), ["DECL", "INPUT", "LOAD", "PRINT", "HALT"])

    def test_variable_only_read_by_input_is_kept(self):
        # input(x) still consumes a value, so x and its INPUT stay
        self.assertEqual(ops("int x; input(x);"), ["DECL", "INPUT", "HALT"])


class SameBehaviourTests(unittest.TestCase):
    CASES = {
        "01_basic_io.citu": [[19, 88], [0, 0], [-4, 100]],
        "02_eligibility.citu": [[20, True], [20, False], [15, True], [18, True]],
        "03_even_odd_countdown.citu": [[0], [1], [5], [8]],
        "04_scopes.citu": [[3, True, False], [3, True, True], [2, False], [0, True]],
        "05_short_circuit.citu": [[0], [4], [20]],
        "06_optimizer.citu": [[5, True], [3, False], [0, True], [1001, True]],
    }

    def test_examples_print_the_same(self):
        for name, input_sets in self.CASES.items():
            with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
                plain, opt, _ = both(f.read())
            for inputs in input_sets:
                with self.subTest(example=name, inputs=inputs):
                    self.assertEqual(run(opt, inputs), run(plain, inputs))

    def test_optimized_never_longer_and_always_verifies(self):
        for name in self.CASES:
            with open(os.path.join(EXAMPLES, name), encoding="utf-8") as f:
                plain, opt, _ = both(f.read())
            with self.subTest(example=name):
                self.assertLessEqual(len(opt), len(plain))
                verify(opt)

    def test_random_programs_print_the_same(self):
        """300 random programs with constants, variables, &&, ||, agar and
        jab tak: the optimized code must print exactly what the plain code
        prints (or fail with the same division by zero, or loop forever in
        both)."""
        rng = random.Random(23023)

        def int_expr(d):
            if d == 0 or rng.random() < 0.3:
                return rng.choice(["x", "y", str(rng.randint(0, 9)), "0", "1"])
            op = rng.choice(["+", "-", "*", "/", "%"])
            left, right = int_expr(d - 1), int_expr(d - 1)
            if op in ("/", "%") and right == "0":
                right = "1"                       # constant 0 is a semantic error
            return f"({left} {op} {right})"

        def bool_expr(d):
            if d == 0 or rng.random() < 0.25:
                return rng.choice(["b", "true", "false", f"{int_expr(1)} < {int_expr(1)}"])
            kind = rng.choice(["&&", "||", "!", "==", "cmp"])
            if kind == "!":
                return f"!({bool_expr(d - 1)})"
            if kind == "cmp":
                return f"{int_expr(d - 1)} {rng.choice(['<', '<=', '>', '>=', '==', '!='])} {int_expr(d - 1)}"
            if kind == "==":
                return f"({bool_expr(d - 1)}) == {rng.choice(['true', 'false'])}"
            return f"({bool_expr(d - 1)}) {kind} ({bool_expr(d - 1)})"

        shrunk = 0
        for k in range(300):
            body = (f"int x; int y; bool b; input(x); input(y); input(b);\n"
                    f"print({int_expr(3)});\nprint({bool_expr(3)});\n"
                    f'agar ({bool_expr(3)}) {{ print("then"); }} magar {{ print("else"); }}\n'
                    f'jab tak (x > 0 && {bool_expr(2)}) {{ print(x); x--; }}\nprint("end");')
            plain, opt, _ = both("main() {\n" + body + "\n}")
            verify(opt)
            shrunk += len(opt) < len(plain)
            for inputs in ([3, 2, True], [0, 0, False], [5, -3, True]):
                self.assertEqual(run(opt, inputs), run(plain, inputs), body)
        self.assertGreater(shrunk, 250)


class CliTests(unittest.TestCase):
    def test_optimizer_example_halves_the_code(self):
        with open(os.path.join(EXAMPLES, "06_optimizer.citu"), encoding="utf-8") as f:
            plain, opt, report = both(f.read())
        self.assertEqual((len(plain), len(opt)), (48, 25))
        self.assertEqual(report["unused_decl_removed"], 1)
        self.assertEqual(report["branches_removed"], 1)
        self.assertIn(86400, [i.get("value") for i in opt])
        self.assertEqual(run(opt, [1001, True])[:4], ["1001", "86400", "Constants folded", "Discount"])

    def test_ir_json_is_optimized_with_report(self):
        out = tempfile.mkdtemp()
        proc = subprocess.run([sys.executable, CLI, os.path.join(EXAMPLES, "05_short_circuit.citu"), "--out", out,
                               "-O1"], capture_output=True, text=True)   # the part 2 level (Phase 5 adds -O2 / -O3)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("optimized: 32 -> 26 instructions", proc.stdout)
        with open(os.path.join(out, "05_short_circuit", "ir.json"), encoding="utf-8") as f:
            ir = json.load(f)
        self.assertEqual(ir["format"], "citu-vm-v1")
        self.assertTrue(ir["optimized"])
        self.assertEqual(ir["optimization"]["instructions_before"], 32)
        self.assertEqual(ir["optimization"]["instructions_after"], len(ir["instructions"]))

    def test_no_opt_writes_part1_code(self):
        out = tempfile.mkdtemp()
        proc = subprocess.run([sys.executable, CLI, os.path.join(EXAMPLES, "05_short_circuit.citu"), "--out", out,
                               "--no-opt"], capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        with open(os.path.join(out, "05_short_circuit", "ir.json"), encoding="utf-8") as f:
            ir = json.load(f)
        self.assertFalse(ir["optimized"])
        self.assertNotIn("optimization", ir)
        self.assertEqual(len(ir["instructions"]), 32)


if __name__ == "__main__":
    unittest.main()
