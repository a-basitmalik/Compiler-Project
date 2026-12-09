"""Citu Optimizer 1 (Phase 5): machine-independent optimization.

Works on the instruction list that Phase 4 part 2 produces, but only uses
facts about the *program* (which values variables hold, which values are
still needed), never facts about the stack machine. The same analysis would
work for any target.

1. Basic blocks and a control-flow graph (CFG) are built from the code.
2. Constant propagation (forward data-flow over the CFG). Citu has no
   assignment: a variable gets a value only from DECL (0 / false), input(),
   ++ and --. The analysis tracks, at every point, which variables are known
   to hold one constant on every path:
       int i; i++; i++; print(i * 10);   ->   print(20)
   A variable becomes unknown after input() and where paths with different
   values meet (for example at the top of a loop).
3. Folding on the instruction list: after constants have been propagated,
   PUSH a, PUSH b, ADD  ->  PUSH (a + b), the identities x + 0, 0 + x, x - 0,
   x * 1, 1 * x, x / 1 and ! ! x, and constant branches:
       PUSH_BOOL true,  JUMP_IF_FALSE t  ->  (nothing)
       PUSH_BOOL false, JUMP_IF_FALSE t  ->  JUMP t
   As in part 2, a division whose divisor is 0 is never folded.
4. Dead code elimination with liveness analysis (backward data-flow).
   An ++ or -- whose result is never read again on any path is removed.
   input() is never removed: it still consumes a value.

The passes repeat, together with the part 2 peephole pass (jump threading,
unreachable code, unused declarations), until nothing changes. The part 1
verifier checks the result.
"""

from codegen import verify
from optimizer import _renumber, peephole

NAC = object()        # "not a constant": the variable may hold different values here
FOLD = {
    "ADD": lambda a, b: a + b, "SUB": lambda a, b: a - b, "MUL": lambda a, b: a * b,
    "DIV": lambda a, b: int(a / b), "MOD": lambda a, b: a - b * int(a / b),
    "LT": lambda a, b: a < b, "LE": lambda a, b: a <= b, "GT": lambda a, b: a > b,
    "GE": lambda a, b: a >= b, "EQ": lambda a, b: a == b, "NE": lambda a, b: a != b,
}
PUSH = ("PUSH_INT", "PUSH_BOOL")


# ---- control-flow graph -------------------------------------------------------
def basic_blocks(code):
    """Split the code into basic blocks. Returns (blocks, successors) where a
    block is (first_pc, last_pc) and successors[i] lists block indexes."""
    leaders = {0}
    for ins in code:
        if "target" in ins:
            leaders.update((ins["target"], ins["pc"] + 1))
        if ins["op"] == "HALT":
            leaders.add(ins["pc"] + 1)
    starts = sorted(pc for pc in leaders if pc < len(code))
    blocks = [(s, (starts[i + 1] if i + 1 < len(starts) else len(code)) - 1) for i, s in enumerate(starts)]
    index = {s: i for i, (s, _) in enumerate(blocks)}
    succ = []
    for i, (_, last) in enumerate(blocks):
        ins = code[last]
        out = []
        if "target" in ins:
            out.append(index[ins["target"]])
        if ins["op"] not in ("JUMP", "HALT") and i + 1 < len(blocks):
            out.append(i + 1)
        succ.append(out)
    return blocks, succ


def _predecessors(succ):
    pred = [[] for _ in succ]
    for b, outs in enumerate(succ):
        for s in outs:
            pred[s].append(b)
    return pred


# ---- 2. constant propagation -------------------------------------------------
def _same(a, b):
    return a is b or (a is not NAC and b is not NAC and type(a) is type(b) and a == b)


def _meet(states):
    """Join the variable facts of several incoming paths. A variable missing
    from a path is not declared there yet, so that path says nothing about it."""
    out = {}
    for st in states:
        for var, val in st.items():
            if var not in out:
                out[var] = val
            elif not _same(out[var], val):
                out[var] = NAC
    return out


def _transfer(ins, state):
    op = ins["op"]
    if op == "DECL":
        state[ins["symbol"]] = False if ins["datatype"] == "bool" else 0
    elif op == "INPUT":
        state[ins["symbol"]] = NAC
    elif op in ("INC", "DEC"):
        v = state.get(ins["symbol"], NAC)
        state[ins["symbol"]] = NAC if v is NAC else v + (1 if op == "INC" else -1)


def propagate_constants(code, stats):
    """Replace LOAD x by the constant x is known to hold on every path."""
    blocks, succ = basic_blocks(code)
    pred = _predecessors(succ)
    state_in = [None] * len(blocks)
    state_in[0] = {}
    work = [0]
    while work:                                    # forward data-flow to a fixed point
        b = work.pop()
        state = dict(state_in[b])
        for pc in range(blocks[b][0], blocks[b][1] + 1):
            _transfer(code[pc], state)
        for s in succ[b]:
            new = _meet([state_in[s], state]) if state_in[s] is not None else state
            if state_in[s] is None or any(not _same(new.get(k), state_in[s].get(k)) for k in set(new) | set(state_in[s])):
                state_in[s] = new
                work.append(s)
    code = [dict(i) for i in code]
    for b, (first, last) in enumerate(blocks):
        if state_in[b] is None:                    # unreachable block: the peephole pass removes it
            continue
        state = dict(state_in[b])
        for pc in range(first, last + 1):
            ins = code[pc]
            if ins["op"] == "LOAD":
                v = state.get(ins["symbol"], NAC)
                if v is not NAC:
                    code[pc] = {"pc": pc, "op": "PUSH_BOOL" if isinstance(v, bool) else "PUSH_INT",
                                "line": ins["line"], "value": v}
                    stats["constants_propagated"] += 1
            _transfer(ins, state)
    return code


# ---- 3. folding on the instruction list ----------------------------------------
def fold(code, stats):
    """Constant folding, identities and constant branches inside basic blocks."""
    code = [dict(i) for i in code]
    blocks, _ = basic_blocks(code)
    dead = set()
    for first, last in blocks:
        live = list(range(first, last + 1))       # pcs of this block that are still kept, in order
        changed = True
        while changed:
            changed = False
            for k in range(len(live)):
                a = code[live[k]]
                b = code[live[k + 1]] if k + 1 < len(live) else None
                c = code[live[k + 2]] if k + 2 < len(live) else None
                if c and a["op"] in PUSH and b["op"] in PUSH and c["op"] in FOLD:
                    if c["op"] in ("DIV", "MOD") and b["value"] == 0:
                        continue                        # stays a runtime error
                    v = FOLD[c["op"]](a["value"], b["value"])
                    a.update(op="PUSH_BOOL" if isinstance(v, bool) else "PUSH_INT", value=v)
                    dead.update((live[k + 1], live[k + 2]))
                    del live[k + 1:k + 3]
                    stats["ir_folded"] += 1
                elif c and a["op"] == "PUSH_INT" and b["op"] in ("LOAD",) + PUSH and (
                        (a["value"] == 0 and c["op"] == "ADD") or (a["value"] == 1 and c["op"] == "MUL")):
                    dead.update((live[k], live[k + 2]))   # 0 + x, 1 * x
                    del live[k + 2]
                    del live[k]
                    stats["ir_simplified"] += 1
                elif b and a["op"] in PUSH and b["op"] in ("NEG", "NOT"):
                    a["value"] = -a["value"] if b["op"] == "NEG" else not a["value"]
                    dead.add(live[k + 1])
                    del live[k + 1]
                    stats["ir_folded"] += 1
                elif b and ((a["op"] == "PUSH_INT" and a["value"] == 0 and b["op"] in ("ADD", "SUB")) or
                            (a["op"] == "PUSH_INT" and a["value"] == 1 and b["op"] in ("MUL", "DIV")) or
                            (a["op"] == "NOT" and b["op"] == "NOT")):
                    dead.update((live[k], live[k + 1]))   # x + 0, x - 0, x * 1, x / 1, ! ! x
                    del live[k:k + 2]
                    stats["ir_simplified"] += 1
                elif b and a["op"] == "PUSH_BOOL" and b["op"] == "JUMP_IF_FALSE":
                    if a["value"]:
                        dead.update((live[k], live[k + 1]))
                        del live[k:k + 2]
                    else:
                        a.clear()
                        a.update(pc=live[k], op="JUMP", line=b["line"], target=b["target"])
                        dead.add(live[k + 1])
                        del live[k + 1]
                    stats["branches_folded"] += 1
                else:
                    continue
                changed = True
                break
    if dead:
        code = _renumber(code, {i["pc"] for i in code} - dead)
    return code


# ---- 4. liveness and dead code elimination -------------------------------------
def _use_def(ins):
    op, sym = ins["op"], ins.get("symbol")
    if op == "LOAD":
        return {sym}, set()
    if op in ("INC", "DEC"):
        return {sym}, {sym}
    if op in ("DECL", "INPUT"):
        return set(), {sym}
    return set(), set()


def remove_dead_updates(code, stats):
    """Remove ++ / -- whose new value no later instruction can read."""
    blocks, succ = basic_blocks(code)
    live_in = [set() for _ in blocks]
    changed = True
    while changed:                                 # backward data-flow to a fixed point
        changed = False
        for b in reversed(range(len(blocks))):
            live = set().union(*(live_in[s] for s in succ[b])) if succ[b] else set()
            for pc in range(blocks[b][1], blocks[b][0] - 1, -1):
                use, define = _use_def(code[pc])
                live = (live - define) | use
            if live != live_in[b]:
                live_in[b], changed = live, True
    dead = set()
    for b, (first, last) in enumerate(blocks):
        live = set().union(*(live_in[s] for s in succ[b])) if succ[b] else set()
        for pc in range(last, first - 1, -1):
            ins = code[pc]
            if ins["op"] in ("INC", "DEC") and ins["symbol"] not in live:
                dead.add(pc)
                stats["dead_updates_removed"] += 1
                continue
            use, define = _use_def(ins)
            live = (live - define) | use
    return _renumber(code, {i["pc"] for i in code} - dead) if dead else code


def optimize(code, stats=None):
    """Optimizer 1. Returns (code, stats)."""
    stats = stats if stats is not None else {}
    for key in ("constants_propagated", "ir_folded", "ir_simplified", "branches_folded", "dead_updates_removed",
                "jumps_threaded", "jumps_removed", "unreachable_removed", "unused_decl_removed"):
        stats.setdefault(key, 0)
    while True:
        before = [(i["op"], i.get("value"), i.get("symbol"), i.get("target")) for i in code]
        code = propagate_constants(code, stats)
        code = fold(code, stats)
        code = remove_dead_updates(code, stats)
        code = peephole(code, stats)
        verify(code)
        if [(i["op"], i.get("value"), i.get("symbol"), i.get("target")) for i in code] == before:
            return code, stats
