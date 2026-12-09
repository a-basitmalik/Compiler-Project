"""Citu code generator (Phase 4, part 1).

Turns the annotated AST from the semantic analyzer into a flat list of
instructions for a small stack machine. Each instruction has a program
counter (pc), an operation (op), the source line it came from, and the
fields that operation needs.

Variables are addressed by their symbol ID (SY001, SY002, ...), not by
name, so two variables with the same name in different blocks never
clash. Jumps are first emitted with a label and patched to a real pc once
the label's position is known (backpatching).

    Stack effect   Operation
    0 -> 0         DECL symbol, datatype     create the variable (0 / false)
    0 -> 0         INPUT symbol, datatype    read a value into the variable
    0 -> 1         PUSH_INT value / PUSH_BOOL value
    0 -> 1         LOAD symbol
    2 -> 1         ADD SUB MUL DIV MOD  LT LE GT GE  EQ NE
    1 -> 1         NEG  NOT
    1 -> 0         PRINT datatype            print the value on top of the stack
    0 -> 0         PRINT_STR text
    0 -> 0         INC symbol / DEC symbol
    0 -> 0         JUMP target
    1 -> 0         JUMP_IF_FALSE target
    0 -> 0         HALT

&& and || are compiled with jumps (short-circuit), so the right side is
skipped when the left side already decides the result. This matters for
code like  agar (n != 0 && 10 / n > 2).

citu-vm-v2 (Phase 5, Optimizer 2) adds superinstructions for the same machine:
    1 -> 1         ADD_I ... NE_I value       the right operand is built in
    2 -> 0         JUMP_UNLESS cmp, target    compare and jump when false
    1 -> 0         JUMP_UNLESS_I cmp, value, target
    1 -> 0         JUMP_IF_TRUE target
    0 -> 0         PRINT_VAR symbol, datatype
    0 -> 0         ADD_TO symbol, amount      a run of ++ / --
    1 -> 2         DUP                        copy the top of the stack
"""

from lexer import CituError


class CodegenError(CituError):
    def __init__(self, message, line, column):
        super().__init__("codegen", message, line, column)


BINARY_OPS = {
    "+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "%": "MOD",
    "<": "LT", "<=": "LE", ">": "GT", ">=": "GE",
    "==": "EQ", "!=": "NE",
}

# How many values each operation takes from the stack and leaves on it.
STACK_EFFECT = {
    "DECL": (0, 0), "INPUT": (0, 0), "PUSH_INT": (0, 1), "PUSH_BOOL": (0, 1),
    "LOAD": (0, 1), "NEG": (1, 1), "NOT": (1, 1), "PRINT": (1, 0), "PRINT_STR": (0, 0),
    "INC": (0, 0), "DEC": (0, 0), "JUMP": (0, 0), "JUMP_IF_FALSE": (1, 0), "HALT": (0, 0),
    **{op: (2, 1) for op in BINARY_OPS.values()},
    # citu-vm-v2: superinstructions added by Optimizer 2 (Phase 5)
    **{op + "_I": (1, 1) for op in BINARY_OPS.values()},   # ADD_I c ... NE_I c: right operand built in
    "JUMP_UNLESS": (2, 0), "JUMP_UNLESS_I": (1, 0), "JUMP_IF_TRUE": (1, 0),
    "PRINT_VAR": (0, 0), "ADD_TO": (0, 0), "DUP": (1, 2),
}
UNCONDITIONAL = ("JUMP",)


class Label:
    """A jump target whose pc is filled in once it is placed."""

    def __init__(self, name):
        self.name = name
        self.pc = None


class CodeGenerator:
    def __init__(self):
        self.code = []
        self.label_count = 0
        self.patches = []          # (instruction, Label) pairs waiting for a pc

    # ---- emitting ----------------------------------------------------------
    def emit(self, op, line, **fields):
        ins = {"pc": len(self.code), "op": op, "line": line}
        ins.update(fields)
        self.code.append(ins)
        return ins

    def new_label(self, hint):
        self.label_count += 1
        return Label(f"L{self.label_count}_{hint}")

    def jump(self, op, label, line):
        ins = self.emit(op, line, target=None)
        self.patches.append((ins, label))
        return ins

    def place(self, label):
        label.pc = len(self.code)

    def backpatch(self):
        for ins, label in self.patches:
            if label.pc is None:  # pragma: no cover - every label is placed
                raise CodegenError(f"Label {label.name} was never placed", ins["line"], 0)
            ins["target"] = label.pc
        self.patches = []

    # ---- program and statements --------------------------------------------
    def program(self, node):
        self.block(node["body"])
        self.emit("HALT", node["line"])
        self.backpatch()
        return self.code

    def block(self, node):
        for stmt in node["statements"]:
            self.statement(stmt)

    def statement(self, node):
        kind = node["kind"]
        line = node["line"]
        if kind == "VarDecl":
            self.emit("DECL", line, symbol=node["symbol_id"], name=node["name"], datatype=node["datatype"])
        elif kind == "Input":
            self.emit("INPUT", line, symbol=node["symbol_id"], name=node["name"],
                      datatype=self.types[node["symbol_id"]])
        elif kind == "Print":
            value = node["value"]
            if value["kind"] == "StringLiteral":
                self.emit("PRINT_STR", line, text=value["value"])
            else:
                self.expression(value)
                self.emit("PRINT", line, datatype=value["datatype"])
        elif kind == "Update":
            self.emit("INC" if node["op"] == "++" else "DEC", line, symbol=node["symbol_id"], name=node["name"])
        elif kind == "If":
            self.if_statement(node)
        elif kind == "While":
            self.while_statement(node)
        elif kind == "Block":
            self.block(node)
        else:  # pragma: no cover - the semantic analyzer only passes known kinds
            raise CodegenError(f"Cannot generate code for '{kind}'", line, node["column"])

    def if_statement(self, node):
        #     <condition>
        #     JUMP_IF_FALSE else      (or end, without magar)
        #     <then block>
        #     JUMP end
        # else:
        #     <magar block>
        # end:
        line = node["line"]
        end = self.new_label("end_if")
        self.expression(node["condition"])
        if node["otherwise"] is None:
            self.jump("JUMP_IF_FALSE", end, line)
            self.block(node["then"])
        else:
            other = self.new_label("magar")
            self.jump("JUMP_IF_FALSE", other, line)
            self.block(node["then"])
            self.jump("JUMP", end, line)
            self.place(other)
            self.block(node["otherwise"])
        self.place(end)

    def while_statement(self, node):
        # top:
        #     <condition>
        #     JUMP_IF_FALSE end
        #     <body>
        #     JUMP top
        # end:
        line = node["line"]
        top, end = self.new_label("jab_tak"), self.new_label("end_loop")
        self.place(top)
        self.expression(node["condition"])
        self.jump("JUMP_IF_FALSE", end, line)
        self.block(node["body"])
        self.jump("JUMP", top, line)
        self.place(end)

    # ---- expressions -------------------------------------------------------
    def expression(self, node):
        kind = node["kind"]
        line = node["line"]
        if kind == "IntLiteral":
            self.emit("PUSH_INT", line, value=node["value"])
        elif kind == "BoolLiteral":
            self.emit("PUSH_BOOL", line, value=node["value"])
        elif kind == "Variable":
            self.emit("LOAD", line, symbol=node["symbol_id"], name=node["name"])
        elif kind == "Unary":
            self.expression(node["operand"])
            self.emit("NOT" if node["op"] == "!" else "NEG", line)
        elif kind == "Binary" and node["op"] in ("&&", "||"):
            self.logical(node)
        elif kind == "Binary":
            self.expression(node["left"])
            self.expression(node["right"])
            self.emit(BINARY_OPS[node["op"]], line)
        else:  # pragma: no cover
            raise CodegenError(f"Cannot generate code for '{kind}'", line, node["column"])

    def logical(self, node):
        # a && b                       a || b
        #     <a>                          <a>
        #     JUMP_IF_FALSE short          JUMP_IF_FALSE right
        #     <b>                          PUSH_BOOL true
        #     JUMP end                     JUMP end
        # short:                       right:
        #     PUSH_BOOL false              <b>
        # end:                         end:
        line = node["line"]
        end = self.new_label("end_logic")
        self.expression(node["left"])
        if node["op"] == "&&":
            short = self.new_label("and_false")
            self.jump("JUMP_IF_FALSE", short, line)
            self.expression(node["right"])
            self.jump("JUMP", end, line)
            self.place(short)
            self.emit("PUSH_BOOL", line, value=False)
        else:
            right = self.new_label("or_right")
            self.jump("JUMP_IF_FALSE", right, line)
            self.emit("PUSH_BOOL", line, value=True)
            self.jump("JUMP", end, line)
            self.place(right)
            self.expression(node["right"])
        self.place(end)


def verify(code):
    """Check that the instruction list is well formed: every jump lands on a
    real instruction, the stack never underflows, every path reaches an
    instruction with the same stack depth, and the program ends with HALT at
    depth 0. Returns the largest stack depth the program needs."""
    if not code or code[-1]["op"] != "HALT":
        raise CodegenError("The program must end with HALT", code[-1]["line"] if code else 0, 0)
    depth_at = {0: 0}
    work = [0]
    max_depth = 0
    while work:
        pc = work.pop()
        ins = code[pc]
        if ins["pc"] != pc:
            raise CodegenError(f"Instruction {pc} has pc {ins['pc']}", ins["line"], 0)
        pops, pushes = STACK_EFFECT[ins["op"]]
        depth = depth_at[pc]
        if depth < pops:
            raise CodegenError(f"Stack underflow at pc {pc} ({ins['op']})", ins["line"], 0)
        after = depth - pops + pushes
        max_depth = max(max_depth, after)
        if ins["op"] == "HALT":
            if after != 0:
                raise CodegenError(f"{after} value(s) left on the stack at HALT", ins["line"], 0)
            continue
        nexts = []
        if "target" in ins:                         # JUMP, JUMP_IF_FALSE and the v2 conditional jumps
            t = ins["target"]
            if not isinstance(t, int) or not 0 <= t < len(code):
                raise CodegenError(f"Jump at pc {pc} goes to {t}, outside the program", ins["line"], 0)
            nexts.append(t)
        if ins["op"] not in UNCONDITIONAL:
            nexts.append(pc + 1)
        for n in nexts:
            if n in depth_at:
                if depth_at[n] != after:
                    raise CodegenError(f"Stack depth {depth_at[n]} and {after} meet at pc {n}",
                                       code[n]["line"], 0)
            else:
                depth_at[n] = after
                work.append(n)
    return max_depth


def generate(program, symbols):
    """Generate code for an annotated AST. `symbols` is the analyzer's symbol
    list. Returns (instructions, max_stack_depth)."""
    gen = CodeGenerator()
    gen.types = {s.symbol_id: s.datatype for s in symbols}
    code = gen.program(program)
    return code, verify(code)


def listing(code):
    """A readable listing of the instructions, one per line."""
    rows = []
    for ins in code:
        args = []
        for key in ("symbol", "name", "datatype", "cmp", "value", "amount", "text", "target"):
            if key in ins:
                v = ins[key]
                if key == "text":
                    v = '"' + v.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t").replace('"', '\\"') + '"'
                elif key == "value" and isinstance(v, bool):
                    v = "true" if v else "false"
                elif key == "target":
                    v = f"-> {v}"
                args.append(str(v))
        rows.append(f"{ins['pc']:>4}  {ins['op']:<14}{' '.join(args):<34}; line {ins['line']}")
    return "\n".join(rows)
