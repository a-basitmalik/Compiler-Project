"""Command-line runner for the Citu compiler front end.

    python3 src/citu.py examples/01_basic_io.citu
    python3 src/citu.py examples/01_basic_io.citu --tokens-only
    python3 src/citu.py examples/01_basic_io.citu --parse-only
    python3 src/citu.py examples/01_basic_io.citu --check-only
    python3 src/citu.py examples/01_basic_io.citu --show-ir
    python3 src/citu.py examples/01_basic_io.citu --show-ir --no-opt
    python3 src/citu.py examples/08_optimizer2.citu --show-ir -O2

Phase 6 (executable generation and linking):
    python3 src/citu.py examples/02_eligibility.citu --exe          .casm .cobj .cxe .map
    python3 src/citu.py examples/02_eligibility.citu -S             stop after the assembly
    python3 src/citu.py examples/02_eligibility.citu -c             stop after the object file
    python3 src/citu.py examples/02_eligibility.citu --run --input in.txt   build, run, output.txt
    python3 src/citu.py examples/02_eligibility.citu --exe --standalone     + a file you can start directly

Optimization levels (Phase 5): -O0 is the plain part 1 code (same as
--no-opt), -O1 adds the Phase 4 part 2 optimizer, -O2 adds Optimizer 1
(machine-independent) and -O3, the default, adds Optimizer 2 (machine-
dependent). -O3 code uses the citu-vm-v2 instruction set. Writes its output to build/<program>/. On an error it writes
diagnostics.json instead and exits with status 1.
"""

import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from lexer import CituError, tokenize  # noqa: E402
from parser import parse  # noqa: E402
from semantic import analyze  # noqa: E402
from codegen import listing  # noqa: E402
from pipeline import compile_ir  # noqa: E402
from linker import LinkError  # noqa: E402
import toolchain  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTPUTS = ("tokens.json", "ast.json", "symbols.json", "ir.json")


def write_json(path, data):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")


def compile_file(path, out_root=None, tokens_only=False, parse_only=False, check_only=False, optimize=True, level=3):
    """Compile one file. Returns (ok, output_folder, error, instructions, report)."""
    name = os.path.splitext(os.path.basename(path))[0]
    out_dir = os.path.join(out_root or os.path.join(ROOT, "build"), name)
    os.makedirs(out_dir, exist_ok=True)
    for old in OUTPUTS + ("diagnostics.json",):
        if os.path.exists(os.path.join(out_dir, old)):
            os.remove(os.path.join(out_dir, old))

    code = None
    report = None
    with open(path, encoding="utf-8") as f:
        source = f.read()
    try:
        tokens = tokenize(source)
        write_json(os.path.join(out_dir, "tokens.json"), {
            "format": "citu-tokens-v1",
            "source": os.path.basename(path),
            "tokens": [t.to_dict() for t in tokens],
        })
        if not tokens_only:
            ast = parse(tokens)
            if not parse_only:
                ast, analyzer = analyze(ast)
                write_json(os.path.join(out_dir, "symbols.json"), {
                    "format": "citu-symbols-v1",
                    "source": os.path.basename(path),
                    "scopes": analyzer.scopes,
                    "symbols": [s.to_dict() for s in analyzer.symbols],
                })
                if not check_only:
                    level = level if optimize else 0
                    code, max_stack, report = compile_ir(ast, analyzer.symbols, level)
                    ir = {
                        "format": "citu-vm-v2" if level == 3 else "citu-vm-v1",
                        "source": os.path.basename(path),
                        "optimized": level > 0,
                        "opt_level": level,
                        "max_stack": max_stack,
                        "variables": [{"symbol_id": s.symbol_id, "name": s.name, "datatype": s.datatype}
                                      for s in analyzer.symbols],
                        "instructions": code,
                    }
                    if report:
                        ir["optimization"] = report
                    write_json(os.path.join(out_dir, "ir.json"), ir)
            write_json(os.path.join(out_dir, "ast.json"), {
                "format": "citu-ast-v1",
                "source": os.path.basename(path),
                "root": ast,
            })
    except CituError as e:
        write_json(os.path.join(out_dir, "diagnostics.json"), {
            "status": "error",
            "source": os.path.basename(path),
            "diagnostic": e.to_dict(),
        })
        # Remove partial output so the folder only holds the diagnostics.
        for old in OUTPUTS:
            if os.path.exists(os.path.join(out_dir, old)):
                os.remove(os.path.join(out_dir, old))
        return False, out_dir, e, None, None
    return True, out_dir, None, code, report


def main(argv=None):
    ap = argparse.ArgumentParser(description="Citu compiler (lexer, parser, semantic analyzer, code generator and optimizers)")
    ap.add_argument("file", help="a .citu source file")
    ap.add_argument("--tokens-only", action="store_true", help="run only the lexer")
    ap.add_argument("--parse-only", action="store_true", help="run the lexer and parser, skip semantic checks")
    ap.add_argument("--check-only", action="store_true", help="stop after the semantic analyzer (no ir.json)")
    ap.add_argument("--show-ir", action="store_true", help="also print the generated instructions")
    ap.add_argument("--no-opt", action="store_true", help="plain part 1 code, without the optimizer (same as -O0)")
    ap.add_argument("-O", dest="level", type=int, choices=(0, 1, 2, 3), default=3,
                    help="optimization level: 0 none, 1 Phase 4 part 2, 2 + Optimizer 1, 3 + Optimizer 2 (default)")
    ap.add_argument("--out", help="output root folder (default: build/)")
    g = ap.add_argument_group("Phase 6: executable generation and linking")
    g.add_argument("--exe", action="store_true", help="assemble, link with the runtime library and write <name>.cxe")
    g.add_argument("-S", dest="asm_only", action="store_true", help="stop after writing the assembly <name>.casm")
    g.add_argument("-c", dest="obj_only", action="store_true", help="stop after writing the object file <name>.cobj")
    g.add_argument("--run", action="store_true", help="build the executable and run it; output also goes to output.txt")
    g.add_argument("--input", help="file to use as the program's input with --run (default: the keyboard)")
    g.add_argument("--strip", action="store_true", help="leave the symbol table out of the executable")
    g.add_argument("--standalone", action="store_true", help="also write <name>, a single file that runs with python3")
    args = ap.parse_args(argv)

    ok, out_dir, err, code, report = compile_file(args.file, args.out, args.tokens_only, args.parse_only,
                                                  args.check_only, not args.no_opt, args.level)
    rel = os.path.relpath(out_dir)
    if not ok:
        print(f"{args.file}:{err.line}:{err.column}: {err.stage} error: {err.message}", file=sys.stderr)
        print(f"wrote {rel}/diagnostics.json", file=sys.stderr)
        return 1
    if args.tokens_only:
        print(f"wrote {rel}/tokens.json")
    elif args.parse_only:
        print(f"wrote {rel}/tokens.json and {rel}/ast.json")
    elif args.check_only:
        print(f"wrote {rel}/tokens.json, {rel}/ast.json and {rel}/symbols.json")
    else:
        print(f"wrote {rel}/tokens.json, {rel}/ast.json, {rel}/symbols.json and {rel}/ir.json")
    if report and report["level"] == 1:
        print(f"optimized: {report['instructions_before']} -> {report['instructions_after']} instructions")
    elif report:
        sizes = report["sizes"]
        stages = [f"{sizes['phase4']} (Phase 4)", f"{sizes['optimizer1']} (Optimizer 1)"]
        if "optimizer2" in sizes:
            stages.append(f"{sizes['optimizer2']} (Optimizer 2)")
        print(f"optimized: {sizes['plain']} -> " + " -> ".join(stages) + " instructions; "
              f"max stack {report['max_stack']['plain']} -> {report['max_stack']['final']}")
    if args.show_ir and code:
        print(listing(code))
    if code and (args.exe or args.asm_only or args.obj_only or args.run or args.standalone):
        return build_and_run(args, code, out_dir)
    return 0


def build_and_run(args, code, out_dir):
    """Phase 6: assembly, object file, link, executable and (with --run) the run itself."""
    name = os.path.basename(out_dir)
    with open(os.path.join(out_dir, "symbols.json"), encoding="utf-8") as f:
        variables = json.load(f)["symbols"]
    stop = "asm" if args.asm_only else "obj" if args.obj_only else None
    for ext in (".casm", ".cobj", ".cxe", ".map", ""):        # "" = the standalone file
        path = os.path.join(out_dir, name + ext)
        if os.path.isfile(path):
            os.remove(path)
    try:
        built = toolchain.build_executable(code, variables, out_dir, name, os.path.basename(args.file),
                                           stop, args.strip, args.standalone)
    except (CituError, LinkError) as e:
        stage = getattr(e, "stage", "linker")
        print(f"{args.file}: {stage} error: {getattr(e, 'message', e)}", file=sys.stderr)
        return 1
    rel = os.path.relpath(out_dir)
    print("wrote " + ", ".join(f"{rel}/{os.path.basename(p)}" for p in built["paths"].values()))
    if "linker" in built:
        ln = built["linker"]
        text, rodata, bss = (ln.segments[s][1] for s in (1, 2, 3))
        print(f"linked {len(ln.objects)} modules ({len(ln.why)} from libcitu.clib), {ln.applied} relocations; "
              f"text {text} B, rodata {rodata} B, bss {bss} B, entry _start = 0x{ln.address['_start']:x}")
    if not args.run or stop:
        return 0
    if args.input:
        with open(args.input, "rb") as f:
            feed = iter(f.read())

        def read():
            b = next(feed, None)
            return b"" if b is None else bytes([b])
    else:
        read = None
    captured = bytearray()

    def write(b):
        captured.extend(b)
        sys.stdout.buffer.write(b)
        sys.stdout.flush()
    print("---- running " + os.path.basename(built["paths"]["cxe"]) + " ----", flush=True)
    try:
        status = toolchain.cvm.Machine(toolchain.cvm.Image(built["exe"]), read=read, write=write).run()
    except toolchain.cvm.Fault as e:
        sys.stdout.flush()
        print(f"runtime error: {e}", file=sys.stderr)
        status = 1
    with open(os.path.join(out_dir, "output.txt"), "wb") as f:
        f.write(captured)
    print(f"---- exit status {status}; output saved to {rel}/output.txt ----")
    return status


if __name__ == "__main__":
    sys.exit(main())
