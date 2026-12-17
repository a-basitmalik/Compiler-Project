// =============================================================================
// Phase 5 Code/Pipeline.hpp  -  the optimization levels
// =============================================================================
//   -O0  Phase 4 part 1 code, no optimization                       (citu-vm-v1)
//   -O1  + Phase 4 part 2: AST folding, condition jumps, peephole
//   -O2  + Optimizer 1: machine-independent (CFG, constant propagation,
//          folding, branch folding, dead-update elimination)
//   -O3  + Optimizer 2: machine-dependent (operand ordering for the stack,
//          superinstructions, load reuse)                            (citu-vm-v2)
// =============================================================================
#pragma once

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

struct IrResult {
    InstructionList Code;     // the final instructions for this level
    int MaxStack = 0;
    Json Report;              // null at -O0
    // Every intermediate stage, for the IDE: {"stage", "code"} in order.
    std::vector<std::pair<std::string, InstructionList>> Stages;
};

IrResult CompileIr(const Json& Program, const std::vector<Symbol>& Symbols, int Level = 3);

}  // namespace Citu
