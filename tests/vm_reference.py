"""Test-only reference run of citu-vm-v1 and citu-vm-v2 code (Phase 5).

Extends the Phase 4 simulator with the Optimizer 2 superinstructions and
counts how many instructions the machine executes (its dispatches), which is
what the machine-dependent optimizations try to reduce."""

BINARY = {
    "ADD": lambda a, b: a + b, "SUB": lambda a, b: a - b, "MUL": lambda a, b: a * b,
    "DIV": lambda a, b: int(a / b), "MOD": lambda a, b: a - b * int(a / b),
    "LT": lambda a, b: a < b, "LE": lambda a, b: a <= b, "GT": lambda a, b: a > b,
    "GE": lambda a, b: a >= b, "EQ": lambda a, b: a == b, "NE": lambda a, b: a != b,
}


def _show(value, datatype):
    return ("true" if value else "false") if datatype == "bool" else str(value)


def execute(code, inputs=(), limit=200000):
    """Run the code. Returns (printed lines, instructions executed, deepest stack).
    Raises ZeroDivisionError on division by zero and AssertionError when the
    step limit is reached (an endless loop)."""
    inputs = list(inputs)
    stack, env, out, pc, steps, deepest = [], {}, [], 0, 0, 0
    while True:
        steps += 1
        if steps > limit:
            raise AssertionError("program did not stop")
        ins = code[pc]
        op = ins["op"]
        pc += 1
        if op == "HALT":
            return out, steps, deepest
        if op == "DECL":
            env[ins["symbol"]] = False if ins["datatype"] == "bool" else 0
        elif op == "INPUT":
            env[ins["symbol"]] = inputs.pop(0)
        elif op in ("PUSH_INT", "PUSH_BOOL"):
            stack.append(ins["value"])
        elif op == "LOAD":
            stack.append(env[ins["symbol"]])
        elif op == "DUP":
            stack.append(stack[-1])
        elif op in BINARY:
            b, a = stack.pop(), stack.pop()
            stack.append(BINARY[op](a, b))
        elif op.endswith("_I") and op[:-2] in BINARY:
            stack.append(BINARY[op[:-2]](stack.pop(), ins["value"]))
        elif op == "NEG":
            stack.append(-stack.pop())
        elif op == "NOT":
            stack.append(not stack.pop())
        elif op == "PRINT":
            out.append(_show(stack.pop(), ins["datatype"]))
        elif op == "PRINT_VAR":
            out.append(_show(env[ins["symbol"]], ins["datatype"]))
        elif op == "PRINT_STR":
            out.append(ins["text"])
        elif op == "INC":
            env[ins["symbol"]] += 1
        elif op == "DEC":
            env[ins["symbol"]] -= 1
        elif op == "ADD_TO":
            env[ins["symbol"]] += ins["amount"]
        elif op == "JUMP":
            pc = ins["target"]
        elif op == "JUMP_IF_FALSE":
            if not stack.pop():
                pc = ins["target"]
        elif op == "JUMP_IF_TRUE":
            if stack.pop():
                pc = ins["target"]
        elif op == "JUMP_UNLESS":
            b, a = stack.pop(), stack.pop()
            if not BINARY[ins["cmp"]](a, b):
                pc = ins["target"]
        elif op == "JUMP_UNLESS_I":
            if not BINARY[ins["cmp"]](stack.pop(), ins["value"]):
                pc = ins["target"]
        else:  # pragma: no cover
            raise AssertionError(f"unknown instruction {op}")
        deepest = max(deepest, len(stack))


def run(code, inputs=()):
    """Printed output, or 'division by zero' / 'does not stop'."""
    try:
        return execute(code, inputs)[0]
    except ZeroDivisionError:
        return "division by zero"
    except AssertionError:
        return "does not stop"
