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

Running the instructions (the VM and `output.txt`) is the next phase.
