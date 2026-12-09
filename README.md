# Citu Compiler Project

Abdul Basit · BSCS23023

Citu is a small teaching language with `int` and `bool` variables, `input`/`print`,
`agar`/`magar` (if/else) and `jab tak` (while) loops. The language design is in
[doc/BSCS23023_Compiler_Project.pdf](doc/BSCS23023_Compiler_Project.pdf).

## Phase 2 - Lexer + Parser

Requires Python 3 only (no outside libraries).

```
python3 src/citu.py examples/01_basic_io.citu
python3 src/citu.py examples/02_eligibility.citu
python3 src/citu.py examples/03_even_odd_countdown.citu
python3 src/citu.py examples/01_basic_io.citu --tokens-only
python3 -m unittest discover -s tests -v
```

Output goes to `build/<program>/`: `tokens.json` (`citu-tokens-v1`) and `ast.json`
(`citu-ast-v1`). On an error, `diagnostics.json` records the stage, message, line and column.

| File | Purpose |
|------|---------|
| `src/lexer.py` | Converts source characters to tokens and reports lexical errors |
| `src/parser.py` | Checks grammar and creates the AST |
| `src/citu.py` | Command-line runner that writes JSON output |
| `examples/` | The three Phase 1 example programs |
| `tests/test_phase2.py` | Lexer, parser and CLI tests |

## Phase 3 - Semantic Analyzer

`src/semantic.py` walks the AST and checks the rules the grammar cannot: variables are
declared before use and only once per block, inner blocks may hide outer names,
`agar` / `jab tak` conditions are `bool`, `++` / `--` need an `int`, operators get operands of
the right type, and dividing by the constant 0 is an error.

```
python3 src/citu.py examples/04_scopes.citu
python3 src/citu.py tests/semantic_errors/bool_update.citu
python3 src/citu.py examples/02_eligibility.citu --parse-only
```

A successful run now also writes `symbols.json` (`citu-symbols-v1`), and `ast.json` carries
each expression's `datatype` and each variable's `symbol_id`.

| File | Purpose |
|------|---------|
| `src/semantic.py` | Scope stack, symbol table and type checks |
| `examples/04_scopes.citu` | Nested blocks and a hidden (shadowed) variable |
| `tests/semantic_errors/` | Six programs that must fail the semantic stage |
| `tests/test_phase3.py` | Semantic analyzer, symbol table and CLI tests |

## Phase 4 (Part 1) - Code Generation

`src/codegen.py` turns the checked, annotated AST into instructions for a small stack machine
and writes them to `ir.json` (`citu-vm-v1`). Variables are addressed by symbol ID, jumps are
backpatched from labels, and `&&` / `||` short-circuit. A verifier checks every jump target
and the stack depth on every path before the file is written.

```
python3 src/citu.py examples/02_eligibility.citu --show-ir
python3 src/citu.py examples/05_short_circuit.citu
python3 src/citu.py examples/01_basic_io.citu --check-only
```

| File | Purpose |
|------|---------|
| `src/codegen.py` | Code generator, backpatching, IR verifier and listing |
| `examples/05_short_circuit.citu` | `&&` that must skip a division, and `\|\|` in a loop |
| `tests/test_phase4.py` | Instruction, control-flow, behaviour, verifier and CLI tests |

## Phase 4 (Part 2) - Slightly Optimized Code Generation

`src/optimizer.py` adds three small, safe passes, and `ir.json` now holds the optimized code
(`"optimized": true`, with an `optimization` report of what changed). `--no-opt` still writes the
plain Part 1 code.

1. **AST pass:** constant folding (`60 * 60 * 24` -> `86400`), identities (`x + 0`, `x * 1`,
   `b == true`, `!!b`, `b || false`, ...) and constant conditions (`agar (2 > 3)` keeps only the
   `magar` block, `jab tak (false)` disappears). A division whose divisor folds to 0 is kept, so it
   still fails when the program runs.
2. **Conditions as jumps:** `agar` / `jab tak` conditions with `&&` / `||` are compiled straight into
   jumps, with no `PUSH_BOOL` values; short-circuit order is unchanged.
3. **Peephole pass:** jump threading, removing jumps to the next instruction, unreachable code and
   declarations of variables that are never used.

```
python3 src/citu.py examples/06_optimizer.citu --show-ir
python3 src/citu.py examples/06_optimizer.citu --show-ir --no-opt
```

| File | Purpose |
|------|---------|
| `src/optimizer.py` | AST optimizer, condition jumps and peephole pass |
| `src/citu.py` | Writes the optimized `ir.json`; new `--no-opt` option |
| `examples/06_optimizer.citu` | Every optimization in one program (48 -> 25 instructions) |
| `tests/test_phase4_part2.py` | Folding, simplification, branch, jump, peephole, same-output and CLI tests |

## Phase 5 - Optimizer 1 and Optimizer 2

Phase 5 adds two optimizers after the Phase 4 code generator. Each level can be chosen with `-O`:

| Level | What runs | Instruction set |
|-------|-----------|-----------------|
| `-O0` (`--no-opt`) | Phase 4 part 1 code | `citu-vm-v1` |
| `-O1` | + Phase 4 part 2 (AST folding, condition jumps, peephole) | `citu-vm-v1` |
| `-O2` | + **Optimizer 1** (machine-independent) | `citu-vm-v1` |
| `-O3` (default) | + **Optimizer 2** (machine-dependent) | `citu-vm-v2` |

**Optimizer 1 - machine-independent** (`src/optimizer1.py`). It splits the code into basic blocks, builds a
control-flow graph and runs two data-flow analyses. Citu has no assignment, so a variable only changes
through its declaration (0 / false), `input`, `++` and `--`:

1. **Constant propagation** (forward): where a variable holds one known value on every path, its `LOAD` becomes
   that constant (`int i; i++; i++; print(i * 10);` prints `20` with no variable at all).
2. **Folding and branch folding** on the instructions: `PUSH a, PUSH b, ADD`, the identities `x + 0`, `0 + x`,
   `x * 1`, `1 * x`, `x / 1`, `!!x`, and conditions that became constant (`agar (debug)` with `debug` always false).
3. **Dead-update elimination** (liveness, backward): a `++` / `--` whose value is never read again is removed.
   `input` is never removed, and a division by a variable that is known to be 0 still fails at run time.

**Optimizer 2 - machine-dependent** (`src/optimizer2.py`), for the Citu stack machine, where every instruction
costs a dispatch and values travel through the operand stack:

1. **Operand ordering**: for `+ * == !=` and the comparisons (mirrored: `a < b` -> `b > a`) the side that needs
   more stack is evaluated first (Ershov numbers), so `a + b * c` needs a stack of 2 instead of 3. `&&` / `||`
   are never reordered.
2. **Superinstructions** (`citu-vm-v2`): `ADD_I c` ... `NE_I c` (immediate operand), `JUMP_UNLESS` /
   `JUMP_UNLESS_I` (compare and branch), `JUMP_IF_TRUE` (`NOT` + branch), `PRINT_VAR`, constant prints become
   `PRINT_STR`, and a run of `++` / `--` becomes one `ADD_TO`.
3. **Load reuse**: `LOAD x, LOAD x` -> `LOAD x, DUP`.

```
python3 src/citu.py examples/07_optimizer1.citu --show-ir -O2
python3 src/citu.py examples/08_optimizer2.citu --show-ir
python3 -m unittest tests.test_phase5 -v
```

| File | Purpose |
|------|---------|
| `src/optimizer1.py` | Basic blocks, CFG, constant propagation, folding, liveness and dead-update elimination |
| `src/optimizer2.py` | Operand ordering, superinstructions and load reuse |
| `src/pipeline.py` | The `-O0` ... `-O3` levels and the stage-by-stage report in `ir.json` |
| `src/codegen.py` | Verifier and listing now also know the `citu-vm-v2` instructions |
| `examples/07_optimizer1.citu` | Optimizer 1: 38 -> 17 instructions at `-O2` (12 at `-O3`) |
| `examples/08_optimizer2.citu` | Optimizer 2: 44 -> 33 instructions, stack 3 -> 2 |
| `tests/vm_reference.py` | Test-only reference run of v1 and v2 code that counts executed instructions |
| `tests/test_phase5.py` | CFG, propagation, dead updates, superinstructions, operand order, same-output and CLI tests |

The two older CLI tests now pass `-O1`, the level they were written for. Running the instructions on the real
VM (and `output.txt`) is the next phase.
