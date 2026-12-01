"""Command-line runner for the Citu compiler front end.

    python3 src/citu.py examples/01_basic_io.citu
    python3 src/citu.py examples/01_basic_io.citu --tokens-only
    python3 src/citu.py examples/01_basic_io.citu --parse-only
    python3 src/citu.py examples/01_basic_io.citu --check-only
    python3 src/citu.py examples/01_basic_io.citu --show-ir
    python3 src/citu.py examples/01_basic_io.citu --show-ir --no-opt

ir.json holds the optimized code (part 2); --no-opt writes the plain part 1
code instead. Writes its output to build/<program>/. On an error it writes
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
from codegen import generate, listing  # noqa: E402
from optimizer import generate_optimized  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTPUTS = ("tokens.json", "ast.json", "symbols.json", "ir.json")


def write_json(path, data):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")


def compile_file(path, out_root=None, tokens_only=False, parse_only=False, check_only=False, optimize=True):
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
                    plain, plain_stack = generate(ast, analyzer.symbols)
                    if optimize:
                        code, max_stack, report = generate_optimized(ast, analyzer.symbols)
                        report = dict(report, instructions_before=len(plain), instructions_after=len(code))
                    else:
                        code, max_stack = plain, plain_stack
                    ir = {
                        "format": "citu-vm-v1",
                        "source": os.path.basename(path),
                        "optimized": optimize,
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
    ap = argparse.ArgumentParser(description="Citu compiler (lexer, parser, semantic analyzer and code generator)")
    ap.add_argument("file", help="a .citu source file")
    ap.add_argument("--tokens-only", action="store_true", help="run only the lexer")
    ap.add_argument("--parse-only", action="store_true", help="run the lexer and parser, skip semantic checks")
    ap.add_argument("--check-only", action="store_true", help="stop after the semantic analyzer (no ir.json)")
    ap.add_argument("--show-ir", action="store_true", help="also print the generated instructions")
    ap.add_argument("--no-opt", action="store_true", help="plain part 1 code, without the optimizer")
    ap.add_argument("--out", help="output root folder (default: build/)")
    args = ap.parse_args(argv)

    ok, out_dir, err, code, report = compile_file(args.file, args.out, args.tokens_only, args.parse_only,
                                                  args.check_only, not args.no_opt)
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
    if report:
        print(f"optimized: {report['instructions_before']} -> {report['instructions_after']} instructions")
    if args.show_ir and code:
        print(listing(code))
    return 0


if __name__ == "__main__":
    sys.exit(main())
