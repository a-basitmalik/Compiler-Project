"""Citu Optimizer 2 (Phase 5): machine-dependent optimization for the Citu stack VM.

These optimizations only make sense because of how the target machine works:
every instruction costs one dispatch (fetch + decode), values travel through
an operand stack, and reading a variable is a memory access. They rewrite the
code into the extended instruction set citu-vm-v2.

1. Operand ordering for the stack (before code generation).
   For a stack machine the deepest stack a binary expression needs is
   max(need(left), need(right) + 1). For + * == != (and the comparisons,
   whose mirror image is used: a < b becomes b > a) the side that needs more
   stack is evaluated first, so the stack stays shallower (Sethi-Ullman /
   Ershov numbers). && and || are never reordered (short-circuit order), and
   evaluating a Citu expression has no side effects, so the result is the same.

2. Superinstructions (after Optimizer 1): common instruction pairs become one
   instruction, so the machine dispatches fewer instructions.
       PUSH_INT c, ADD            ->  ADD_I c        (also SUB MUL DIV MOD and the comparisons)
       LT, JUMP_IF_FALSE t        ->  JUMP_UNLESS LT t           (compare and branch)
       LT_I c, JUMP_IF_FALSE t    ->  JUMP_UNLESS_I LT c t
       NOT, JUMP_IF_FALSE t       ->  JUMP_IF_TRUE t
       LOAD x, PRINT              ->  PRINT_VAR x
       PUSH_INT 5, PRINT          ->  PRINT_STR "5"
       INC x, INC x, INC x        ->  ADD_TO x 3     (a run of ++ / -- on one variable)

3. Load reuse: LOAD x, LOAD x  ->  LOAD x, DUP  (copying the top of the stack
   is cheaper than a second memory read; this also covers x * x).

All rewrites stay inside one basic block, so no jump lands in the middle of
a superinstruction. The extended verifier checks the result.
"""

import copy

from codegen import verify
from optimizer import _renumber
from optimizer1 import basic_blocks

CMP = ("LT", "LE", "GT", "GE", "EQ", "NE")
ARITH = ("ADD", "SUB", "MUL", "DIV", "MOD")
MIRROR = {"<": ">", ">": "<", "<=": ">=", ">=": "<=", "==": "==", "!=": "!=", "+": "+", "*": "*"}


# ---- 1. operand ordering ---------------------------------------------------------
def need(node):
    """Stack slots needed to evaluate `node` (its Ershov number)."""
    if node["kind"] == "Unary":
        return need(node["operand"])
    if node["kind"] != "Binary":
        return 1
    if node["op"] in ("&&", "||"):                 # compiled with jumps: one side at a time
        return max(need(node["left"]), need(node["right"]))
    left, right = need(node["left"]), need(node["right"])
    return max(left, right + 1)


class OperandOrder:
    def __init__(self):
        self.swapped = 0

    def program(self, node):
        node = copy.deepcopy(node)
        self.walk(node)
        return node

    def walk(self, node):
        if isinstance(node, list):
            for item in node:
                self.walk(item)
            return
        if not isinstance(node, dict):
            return
        for key in ("body", "statements", "then", "otherwise", "condition", "value", "operand", "left", "right"):
            if key in node and node[key] is not None:
                self.walk(node[key])
        if node.get("kind") == "Binary" and node["op"] in MIRROR and need(node["right"]) > need(node["left"]):
            node["left"], node["right"] = node["right"], node["left"]
            node["op"] = MIRROR[node["op"]]
            self.swapped += 1


# ---- 2 and 3. superinstructions and load reuse -------------------------------------
def _pair(a, b, stats):
    """The instruction that replaces the pair (a, b), or None."""
    if a["op"] == "PUSH_INT" and b["op"] in ARITH + CMP:
        stats["immediate_operands"] += 1
        return {"op": b["op"] + "_I", "line": b["line"], "value": a["value"]}
    if b["op"] == "JUMP_IF_FALSE" and a["op"] in CMP:
        stats["compare_and_branch"] += 1
        return {"op": "JUMP_UNLESS", "line": b["line"], "cmp": a["op"], "target": b["target"]}
    if b["op"] == "JUMP_IF_FALSE" and a["op"] in tuple(c + "_I" for c in CMP):
        stats["compare_and_branch"] += 1
        return {"op": "JUMP_UNLESS_I", "line": b["line"], "cmp": a["op"][:-2], "value": a["value"], "target": b["target"]}
    if a["op"] == "NOT" and b["op"] == "JUMP_IF_FALSE":
        stats["not_branch"] += 1
        return {"op": "JUMP_IF_TRUE", "line": b["line"], "target": b["target"]}
    if a["op"] == "LOAD" and b["op"] == "PRINT":
        stats["print_var"] += 1
        return {"op": "PRINT_VAR", "line": b["line"], "symbol": a["symbol"], "name": a["name"], "datatype": b["datatype"]}
    if a["op"] in ("PUSH_INT", "PUSH_BOOL") and b["op"] == "PRINT":
        stats["print_constant"] += 1
        v = a["value"]
        return {"op": "PRINT_STR", "line": b["line"], "text": ("true" if v else "false") if isinstance(v, bool) else str(v)}
    return None


def superinstructions(code, stats):
    code = [dict(i) for i in code]
    blocks, _ = basic_blocks(code)
    dead = set()
    for first, last in blocks:
        live = list(range(first, last + 1))
        changed = True
        while changed:
            changed = False
            for k in range(len(live)):
                a = code[live[k]]
                # a run of ++ / -- on the same variable
                if a["op"] in ("INC", "DEC", "ADD_TO") and k + 1 < len(live):
                    b = code[live[k + 1]]
                    if b["op"] in ("INC", "DEC") and b["symbol"] == a["symbol"]:
                        amount = a.get("amount", 1 if a["op"] == "INC" else -1) + (1 if b["op"] == "INC" else -1)
                        a.update(op="ADD_TO", amount=amount)
                        dead.add(live[k + 1])
                        del live[k + 1]
                        stats["updates_merged"] += 1
                        if amount == 0:                 # x++ then x--: nothing changes
                            dead.add(live[k])
                            del live[k]
                        changed = True
                        break
                if k + 1 >= len(live):
                    continue
                b = code[live[k + 1]]
                new = _pair(a, b, stats)
                if new is None and a["op"] == "LOAD" and b["op"] == "LOAD" and a["symbol"] == b["symbol"]:
                    b.clear()
                    b.update(pc=live[k + 1], op="DUP", line=a["line"])
                    stats["loads_to_dup"] += 1
                    changed = True
                    break
                if new is None:
                    continue
                new["pc"] = a["pc"]
                code[live[k]] = new
                dead.add(live[k + 1])
                del live[k + 1]
                changed = True
                break
    return _renumber(code, {i["pc"] for i in code} - dead) if dead else code


def optimize(code, stats=None):
    """Optimizer 2 on the instruction list (after Optimizer 1). Returns (code, stats)."""
    stats = stats if stats is not None else {}
    for key in ("immediate_operands", "compare_and_branch", "not_branch", "print_var", "print_constant",
                "updates_merged", "loads_to_dup"):
        stats.setdefault(key, 0)
    code = superinstructions(code, stats)
    verify(code)
    return code, stats
