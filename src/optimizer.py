"""Citu optimizer (Phase 4, part 2: slightly optimized code generation).

Three small, safe passes on top of the part 1 code generator. None of them
changes what a program prints, and none of them hides a runtime error.

1. AST pass (before code generation)
   - constant folding:        2 * 3 + 1        ->  7
                               !(4 > 5)         ->  true
   - algebraic identities:    x + 0, x - 0, x * 1, x / 1, 0 + x, 1 * x  ->  x
                               - - x, ! ! x     ->  x
                               b == true        ->  b      b != false  ->  b
                               b == false       ->  !b     b != true   ->  !b
                               true && b, b && true, false || b, b || false  ->  b
                               false && b       ->  false  true || b   ->  true
   - constant conditions:     agar (true) A magar B   ->  A
                               agar (false) A magar B  ->  B
                               jab tak (false) A       ->  (nothing)

   A division or modulo is never folded when the divisor becomes 0, so the
   program still stops with "division by zero" when it runs. Nothing that
   contains a division is ever thrown away (x * 0 is left alone), for the
   same reason.

2. Code generation of conditions as jumps
   In part 1 an agar / jab tak condition built a bool on the stack and then
   tested it, so a && b produced PUSH_BOOL and extra JUMPs. Here a
   condition is compiled straight into jumps: each part jumps to the false
   branch (or to the body) as soon as the answer is known. Short-circuit
   order is kept.

3. Peephole pass on the instruction list
   - jump threading:          a jump to a JUMP goes straight to its target
   - jump to the next pc:     removed
   - unreachable code:        instructions no path can reach are removed
   - unused variables:        DECL of a variable that is never used is removed

Every pass is followed by the same verifier as part 1.
"""

import copy

from codegen import CodeGenerator, verify

INT_OPS = {
    "+": lambda a, b: a + b,
    "-": lambda a, b: a - b,
    "*": lambda a, b: a * b,
    "/": lambda a, b: int(a / b),          # truncates toward zero, like the VM
    "%": lambda a, b: a - b * int(a / b),
}
COMPARE = {
    "<": lambda a, b: a < b, "<=": lambda a, b: a <= b,
    ">": lambda a, b: a > b, ">=": lambda a, b: a >= b,
    "==": lambda a, b: a == b, "!=": lambda a, b: a != b,
}


def _lit(node, value):
    """A literal node in the place of `node`, keeping its line and column."""
    kind = "BoolLiteral" if isinstance(value, bool) else "IntLiteral"
    return {"kind": kind, "line": node["line"], "column": node["column"], "value": value,
            "datatype": "bool" if isinstance(value, bool) else "int"}


def _is(node, kind, value=None):
    return node["kind"] == kind and (value is None or node["value"] == value)


def _can_fail(node):
    """True when evaluating the expression could stop the program (a division
    or modulo whose divisor is not a known non-zero constant)."""
    if node["kind"] == "Binary":
        if node["op"] in ("/", "%") and not (_is(node["right"], "IntLiteral") and node["right"]["value"] != 0):
            return True
        return _can_fail(node["left"]) or _can_fail(node["right"])
    if node["kind"] == "Unary":
        return _can_fail(node["operand"])
    return False


class AstOptimizer:
    def __init__(self):
        self.stats = {"folded": 0, "simplified": 0, "branches_removed": 0}

    # ---- statements --------------------------------------------------------
    def program(self, node):
        node = copy.deepcopy(node)
        node["body"] = self.block(node["body"])
        return node

    def block(self, node):
        out = []
        for stmt in node["statements"]:
            out.extend(self.statement(stmt))
        node["statements"] = out
        return node

    def statement(self, node):
        """Returns the list of statements that replace `node`."""
        kind = node["kind"]
        if kind == "Print" and node["value"]["kind"] != "StringLiteral":
            node["value"] = self.expr(node["value"])
        elif kind == "Block":
            self.block(node)
        elif kind == "If":
            node["condition"] = self.expr(node["condition"])
            self.block(node["then"])
            if node["otherwise"] is not None:
                self.block(node["otherwise"])
            cond = node["condition"]
            if _is(cond, "BoolLiteral"):
                self.stats["branches_removed"] += 1
                chosen = node["then"] if cond["value"] else node["otherwise"]
                # Keep the chosen branch as a block so its scope is unchanged.
                return [chosen] if chosen is not None and chosen["statements"] else []
        elif kind == "While":
            node["condition"] = self.expr(node["condition"])
            self.block(node["body"])
            if _is(node["condition"], "BoolLiteral", False):
                self.stats["branches_removed"] += 1
                return []
        return [node]

    # ---- expressions -------------------------------------------------------
    def expr(self, node):
        kind = node["kind"]
        if kind == "Unary":
            node["operand"] = a = self.expr(node["operand"])
            if node["op"] == "-" and _is(a, "IntLiteral"):
                return self._folded(node, -a["value"])
            if node["op"] == "!" and _is(a, "BoolLiteral"):
                return self._folded(node, not a["value"])
            if a["kind"] == "Unary" and a["op"] == node["op"]:          # - - x, ! ! x
                return self._simplified(a["operand"])
            return node
        if kind != "Binary":
            return node
        node["left"] = a = self.expr(node["left"])
        node["right"] = b = self.expr(node["right"])
        op = node["op"]
        ai, bi = _is(a, "IntLiteral"), _is(b, "IntLiteral")
        ab, bb = _is(a, "BoolLiteral"), _is(b, "BoolLiteral")

        # constant folding
        if op in INT_OPS and ai and bi:
            if op in ("/", "%") and b["value"] == 0:
                return node                                           # stays a runtime error
            return self._folded(node, INT_OPS[op](a["value"], b["value"]))
        if op in COMPARE and ((ai and bi) or (ab and bb)):
            return self._folded(node, COMPARE[op](a["value"], b["value"]))
        if op == "&&" and ab:
            return self._folded(node, False) if not a["value"] else self._simplified(b)
        if op == "||" and ab:
            return self._folded(node, True) if a["value"] else self._simplified(b)

        # identities that keep the other side exactly as it was
        if op == "&&" and bb and b["value"]:
            return self._simplified(a)
        if op == "||" and bb and not b["value"]:
            return self._simplified(a)
        if op in ("+", "-") and bi and b["value"] == 0:
            return self._simplified(a)
        if op == "+" and ai and a["value"] == 0:
            return self._simplified(b)
        if op in ("*", "/") and bi and b["value"] == 1:
            return self._simplified(a)
        if op == "*" and ai and a["value"] == 1:
            return self._simplified(b)
        if op in ("==", "!=") and (ab or bb) and a.get("datatype") == "bool":
            lit, other = (a, b) if ab else (b, a)
            keep = lit["value"] == (op == "==")                      # b == true / b != false
            if keep:
                return self._simplified(other)
            return self._simplified({"kind": "Unary", "op": "!", "operand": other, "datatype": "bool",
                                     "line": node["line"], "column": node["column"]})
        return node

    def _folded(self, node, value):
        self.stats["folded"] += 1
        return _lit(node, value)

    def _simplified(self, node):
        self.stats["simplified"] += 1
        return self.expr(node) if node["kind"] == "Unary" else node


class OptimizingGenerator(CodeGenerator):
    """The part 1 generator, but agar / jab tak conditions become jumps."""

    def if_statement(self, node):
        line = node["line"]
        end = self.new_label("end_if")
        if node["otherwise"] is None:
            self.condition(node["condition"], end)
            self.block(node["then"])
        else:
            other = self.new_label("magar")
            self.condition(node["condition"], other)
            self.block(node["then"])
            self.jump("JUMP", end, line)
            self.place(other)
            self.block(node["otherwise"])
        self.place(end)

    def while_statement(self, node):
        line = node["line"]
        top, end = self.new_label("jab_tak"), self.new_label("end_loop")
        self.place(top)
        self.condition(node["condition"], end)
        self.block(node["body"])
        self.jump("JUMP", top, line)
        self.place(end)

    def condition(self, node, false_label):
        """Code that falls through when `node` is true and jumps to
        `false_label` when it is false. Nothing is left on the stack."""
        line = node["line"]
        if _is(node, "BoolLiteral"):
            if not node["value"]:
                self.jump("JUMP", false_label, line)
        elif node["kind"] == "Binary" and node["op"] == "&&":
            self.condition(node["left"], false_label)
            self.condition(node["right"], false_label)
        elif node["kind"] == "Binary" and node["op"] == "||":
            try_right, true_label = self.new_label("or_right"), self.new_label("or_true")
            self.condition(node["left"], try_right)
            self.jump("JUMP", true_label, line)
            self.place(try_right)
            self.condition(node["right"], false_label)
            self.place(true_label)
        else:
            self.expression(node)
            self.jump("JUMP_IF_FALSE", false_label, line)


def _renumber(code, keep):
    """Keep the instructions whose pc is in `keep`, renumber them and move
    every jump target to the new pc of the next kept instruction."""
    new_pc, n = {}, 0
    for ins in code:
        new_pc[ins["pc"]] = n
        if ins["pc"] in keep:
            n += 1
    new_pc[len(code)] = n
    out = []
    for ins in code:
        if ins["pc"] in keep:
            ins = dict(ins, pc=new_pc[ins["pc"]])
            if "target" in ins:
                ins["target"] = new_pc[ins["target"]]
            out.append(ins)
    return out


def peephole(code, stats):
    """Jump threading, jumps to the next pc, unreachable code and unused
    declarations, repeated until nothing changes."""
    code = [dict(i) for i in code]
    changed = True
    while changed:
        changed = False
        # 1. thread jumps through unconditional JUMPs
        for ins in code:
            if ins["op"] in ("JUMP", "JUMP_IF_FALSE"):
                seen = set()
                t = ins["target"]
                while code[t]["op"] == "JUMP" and t not in seen and code[t]["target"] != t:
                    seen.add(t)
                    t = code[t]["target"]
                if t != ins["target"]:
                    ins["target"] = t
                    stats["jumps_threaded"] += 1
                    changed = True
        # 2. unreachable instructions
        reach, work = set(), [0]
        while work:
            pc = work.pop()
            if pc in reach or pc >= len(code):
                continue
            reach.add(pc)
            op = code[pc]["op"]
            if op in ("JUMP", "JUMP_IF_FALSE"):
                work.append(code[pc]["target"])
            if op not in ("JUMP", "HALT"):
                work.append(pc + 1)
        # 3. a JUMP to the very next instruction does nothing
        keep = {len(code) - 1}                  # HALT stays, even after an endless loop
        for ins in code:
            if ins["pc"] == len(code) - 1:
                continue
            if ins["pc"] not in reach:
                stats["unreachable_removed"] += 1
                continue
            if ins["op"] == "JUMP" and ins["target"] == ins["pc"] + 1:
                stats["jumps_removed"] += 1
                continue
            keep.add(ins["pc"])
        # 4. declarations of variables that nothing reads or writes
        used = {i["symbol"] for i in code if i["pc"] in keep and i["op"] != "DECL" and "symbol" in i}
        for ins in code:
            if ins["pc"] in keep and ins["op"] == "DECL" and ins["symbol"] not in used:
                keep.discard(ins["pc"])
                stats["unused_decl_removed"] += 1
        if len(keep) != len(code):
            code = _renumber(code, keep)
            changed = True
    return code


def generate_optimized(program, symbols):
    """Optimized code generation. Returns (instructions, max_stack, report)."""
    report = {"folded": 0, "simplified": 0, "branches_removed": 0, "jumps_threaded": 0,
              "jumps_removed": 0, "unreachable_removed": 0, "unused_decl_removed": 0}
    ast_opt = AstOptimizer()
    tree = ast_opt.program(program)
    report.update(ast_opt.stats)
    gen = OptimizingGenerator()
    gen.types = {s.symbol_id: s.datatype for s in symbols}
    code = gen.program(tree)
    verify(code)
    code = peephole(code, report)
    return code, verify(code), report
