# Citu Compiler Project (C++)

Abdul Basit · BSCS23023

Citu is a small teaching language with:
- `int` and `bool` variables;
- `input` and `print`;
- `agar`/`magar` (if/else) and `jab tak` (while) loops;
- assignment with `meindalo`. A lone `=` is a lexer error.

The language design is in
[doc/BSCS23023_Compiler_Project.pdf](doc/BSCS23023_Compiler_Project.pdf).

The compiler is written in C++17. It has six phases plus Citu Studio, a
browser-based environment that shows what every phase produces.

## Repository layout

| Folder | What is in it |
|---|---|
| `Phase 1 Code/` | Language definition (keywords, operators, token kinds), `Grammar.ebnf`. `Shared/` holds `Json`, `CituError`, `TextUtils` and `ByteIo`, which every phase uses |
| `Phase 2 Code/` | `Lexer`, `Token`, `Parser` (LL(1) recursive descent), `ParseTree` |
| `Phase 3 Code/` | `SemanticAnalyzer`: scopes, symbol table, type checks, annotated AST |
| `Phase 4 Code/` | `CodeGenerator` (stack IR + backpatching), `Verifier`, and the -O1 passes: `AstOptimizer`, `OptimizingGenerator`, `Peephole` |
| `Phase 5 Code/` | -O2: `ControlFlowGraph`, `ConstantPropagation`, `InstructionFolding`, `DeadCodeElimination`, `Optimizer1`. -O3: `OperandOrder`, `Superinstructions`. Plus `Pipeline` |
| `Phase 6 Code/` | `Emitter` (IR → assembly), `Assembler`, `ObjectFile`, `Linker`, `Cvm` (the virtual machine), `ObjDump`, `Toolchain`. `runtime/` holds the runtime library in CVM assembly. `Driver/` holds the commands `citu`, `cvm`, `citu-objdump` and `citu-ld` |
| `Presentation/` | Citu Studio: the HTTP server, workspace, artifact collector, the `web/` front end. Also the `examples/` programs and their `inputs/` |
| `doc/` | Language design document |

## Build

You need a C++17 compiler (clang++ or g++) and make.

```
make                 # bin/citu  bin/cvm  bin/citu-objdump  bin/citu-ld  bin/citu-ide
make examples        # compile and run every example (inputs in Presentation/inputs)
make ide             # start Citu Studio on http://localhost:8080
```

## Command line

```
./bin/citu Presentation/examples/09_executable.citu --run -O2 --input Presentation/inputs/09_executable.txt
./bin/citu prog.citu --show-ir -O3        # print the IR listing and the optimizer report
./bin/citu prog.citu --tokens-only        # stop after the lexer (also --parse-only, --check-only)
./bin/citu prog.citu --exe                # build build/prog/prog.cxe (-S: assembly only, -c: object)
./bin/cvm build/prog/prog.cxe             # run it on the CVM
./bin/citu-objdump build/prog/prog.cobj   # inspect an object file
```

Every compile writes `tokens.json`, `ast.json`, `symbols.json` and `ir.json`
to `build/<program>/` (or to `--out DIR`). `./bin/citu --help` lists every
flag.

## Citu Studio (Presentation)

Run `make ide`, then open http://localhost:8080. For another port, use
`./bin/citu-ide --port N`. The server only accepts connections from this
computer.

- **Left sidebar:** your `.citu` files, kept in `Presentation/workspace/`. You can create, rename and delete them. The example programs are copied there the first time it starts.
- **Centre:** the editor, then a strip with one box per phase. **Run** (or Ctrl+Enter) sends the program through every phase. Click a phase to see what it produced:
  - tokens;
  - the parse tree and the AST, drawn as zoomable trees;
  - symbols and scopes;
  - IR at every optimization level;
  - the control-flow graph, with constants and liveness;
  - assembly, the object file, the link map and the executable;
  - the program's output.
- **Right sidebar:** the compiler's own sources, grouped by phase. Click a file to read it.

Each run also writes its real output files to `Presentation/workspace/build/<program>/`.

## Code style

Types, functions, methods, variables and members are all PascalCase
(`ParseStatement`, `MaxStack`, `SymbolTable`). Each source file starts with
a comment block that says what it does.
