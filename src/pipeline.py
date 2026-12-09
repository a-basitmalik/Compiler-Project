"""Optimization levels of the Citu compiler (Phase 5).

    -O0  Phase 4 part 1 code, no optimization            (citu-vm-v1)
    -O1  + Phase 4 part 2: AST folding, condition jumps, peephole
    -O2  + Optimizer 1: machine-independent (CFG, constant propagation,
           folding, branch folding, dead-update elimination)
    -O3  + Optimizer 2: machine-dependent (operand ordering for the stack,
           superinstructions, load reuse)                 (citu-vm-v2)
"""

from codegen import generate, verify
from optimizer import AstOptimizer, OptimizingGenerator, generate_optimized, peephole
import optimizer1
import optimizer2

LEVELS = (0, 1, 2, 3)


def compile_ir(program, symbols, level=3):
    """Code for one optimization level. Returns (instructions, max_stack, report).
    The report is None at -O0."""
    plain, plain_stack = generate(program, symbols)
    if level == 0:
        return plain, plain_stack, None
    if level < 3:
        code, max_stack, stats = generate_optimized(program, symbols)
    else:
        stats = {"folded": 0, "simplified": 0, "branches_removed": 0, "jumps_threaded": 0,
                 "jumps_removed": 0, "unreachable_removed": 0, "unused_decl_removed": 0}
        ast_opt = AstOptimizer()
        tree = ast_opt.program(program)
        stats.update(ast_opt.stats)
        order = optimizer2.OperandOrder()
        tree = order.program(tree)                       # Optimizer 2, before code generation
        gen = OptimizingGenerator()
        gen.types = {s.symbol_id: s.datatype for s in symbols}
        code = gen.program(tree)
        verify(code)
        code = peephole(code, stats)
        stats["operands_reordered"] = order.swapped
    report = {"level": level, "phase4": dict(stats), "sizes": {"plain": len(plain), "phase4": len(code)},
              "max_stack": {"plain": plain_stack}}
    if level >= 2:
        o1 = {}
        code, o1 = optimizer1.optimize(code, o1)
        report["optimizer1"] = o1
        report["sizes"]["optimizer1"] = len(code)
    if level >= 3:
        o2 = {"operands_reordered": stats.pop("operands_reordered")}
        report["phase4"].pop("operands_reordered", None)
        code, o2 = optimizer2.optimize(code, o2)
        report["optimizer2"] = o2
        report["sizes"]["optimizer2"] = len(code)
    max_stack = verify(code)
    report["max_stack"]["final"] = max_stack
    report["instructions_before"], report["instructions_after"] = len(plain), len(code)
    return code, max_stack, report
