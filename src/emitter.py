"""Target code emitter (Phase 6): verified IR (citu-vm-v1 or v2) -> CVM assembly.

This is the back end's instruction selection. The IR from Phases 4 and 5 is
an abstract stack code where a variable is a name (SY001) and print/input are
single instructions. The real machine (cvm.py) only has memory addresses,
32-bit words and system calls, so:

    IR                              CVM assembly
    DECL x                          PUSH 0 / STORE v_x          (re-run each time: a fresh 0 / false)
    INPUT x int|bool                CALL __citu_read_int|bool / STORE v_x
    PUSH_INT n / PUSH_BOOL b        PUSH n / PUSH 1|0
    LOAD x                          LOAD v_x
    ADD ... NE, NEG, NOT, DUP       the same instruction
    ADD_I c ... NE_I c              PUSH c / ADD ...            (CVM has no immediate forms)
    PRINT int|bool                  CALL __citu_print_int|bool
    PRINT_VAR x                     LOAD v_x / CALL __citu_print_...
    PRINT_STR "text"                PUSH str_k / CALL __citu_print_str   (text in .rodata)
    INC / DEC / ADD_TO x, n         ADDM v_x, +1 / -1 / n
    JUMP t / JUMP_IF_FALSE t        JMP L_t / JZ L_t
    JUMP_IF_TRUE t                  JNZ L_t
    JUMP_UNLESS cmp t               cmp / JZ L_t
    JUMP_UNLESS_I cmp c t           PUSH c / cmp / JZ L_t
    HALT                            RET                          (back to crt0, which exits 0)

Variables live in .bss (4 bytes each); identical strings share one .rodata entry.
The print/input routines are not here: they are external symbols that the
linker takes from the runtime library (libcitu.clib).
"""

BIN = ("ADD", "SUB", "MUL", "DIV", "MOD", "LT", "LE", "GT", "GE", "EQ", "NE")
SAME = BIN + ("NEG", "NOT", "DUP")
RUNTIME = {
    ("PRINT", "int"): "__citu_print_int", ("PRINT", "bool"): "__citu_print_bool",
    ("INPUT", "int"): "__citu_read_int", ("INPUT", "bool"): "__citu_read_bool",
}


def escape(text):
    """Text for an .asciz directive: printable ASCII as is, the rest as \\xHH bytes."""
    out = []
    for b in text.encode("utf-8"):
        c = chr(b)
        if c in '"\\':
            out.append("\\" + c)
        elif 32 <= b < 127:
            out.append(c)
        else:
            out.append(f"\\x{b:02x}")
    return "".join(out)


def emit(code, source="program", variables=()):
    """CVM assembly text for verified IR instructions."""
    targets = {ins["target"] for ins in code if "target" in ins}
    strings, symbols, used = {}, [], []
    names = {v["symbol_id"]: v["name"] for v in variables}

    def var(sym):
        if sym not in symbols:
            symbols.append(sym)
        return f"v_{sym}"

    def call(routine):
        if routine not in used:
            used.append(routine)
        return f"        CALL {routine}"

    def string(text):
        if text not in strings:
            strings[text] = f"str_{len(strings)}"
        return strings[text]

    body = []
    for ins in code:
        pc, op = ins["pc"], ins["op"]
        if pc in targets:
            body.append(f"L_{pc}:")
        note = f"    ; {pc:3}: {op}" + (f" (line {ins['line']})" if ins.get("line") else "")
        if op == "DECL":
            lines = ["PUSH 0", f"STORE {var(ins['symbol'])}"]
        elif op == "INPUT":
            lines = [call(RUNTIME[("INPUT", ins["datatype"])]).strip(), f"STORE {var(ins['symbol'])}"]
        elif op == "PUSH_INT":
            lines = [f"PUSH {ins['value']}"]
        elif op == "PUSH_BOOL":
            lines = [f"PUSH {1 if ins['value'] else 0}"]
        elif op == "LOAD":
            lines = [f"LOAD {var(ins['symbol'])}"]
        elif op in SAME:
            lines = [op]
        elif op.endswith("_I") and op[:-2] in BIN:
            lines = [f"PUSH {ins['value']}", op[:-2]]
        elif op == "PRINT":
            lines = [call(RUNTIME[("PRINT", ins["datatype"])]).strip()]
        elif op == "PRINT_VAR":
            lines = [f"LOAD {var(ins['symbol'])}", call(RUNTIME[("PRINT", ins["datatype"])]).strip()]
        elif op == "PRINT_STR":
            lines = [f"PUSH {string(ins['text'])}", call("__citu_print_str").strip()]
        elif op in ("INC", "DEC", "ADD_TO"):
            amount = {"INC": 1, "DEC": -1}.get(op, ins.get("amount"))
            lines = [f"ADDM {var(ins['symbol'])}, {amount}"]
        elif op == "JUMP":
            lines = [f"JMP L_{ins['target']}"]
        elif op == "JUMP_IF_FALSE":
            lines = [f"JZ L_{ins['target']}"]
        elif op == "JUMP_IF_TRUE":
            lines = [f"JNZ L_{ins['target']}"]
        elif op == "JUMP_UNLESS":
            lines = [ins["cmp"], f"JZ L_{ins['target']}"]
        elif op == "JUMP_UNLESS_I":
            lines = [f"PUSH {ins['value']}", ins["cmp"], f"JZ L_{ins['target']}"]
        elif op == "HALT":
            lines = ["RET"]
        else:
            raise ValueError(f"emitter: unknown IR instruction {op}")
        for i, line in enumerate(lines):
            body.append((f"        {line:<28}" + (note if i == 0 else "")).rstrip())

    out = [f"; CVM assembly for {source}, generated by the Citu compiler (Phase 6)",
           "        .text", "        .global main"]
    if used:
        out.append("        .extern " + ", ".join(used))
    out.append("main:")
    out += body
    if strings:
        out += ["", "        .rodata"]
        out += [f'{label}: .asciz "{escape(text)}"' for text, label in strings.items()]
    if symbols:
        out += ["", "        .bss"]
        out += [f"v_{s}: .space 4" + (f"                ; {names[s]}" if s in names else "") for s in symbols]
    return "\n".join(out) + "\n"
