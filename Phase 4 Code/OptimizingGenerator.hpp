// =============================================================================
// Phase 4 Code/OptimizingGenerator.hpp  -  conditions compiled straight into jumps
// =============================================================================
// Phase 4, part 2, pass 2. In part 1 an agar / jab tak condition builds a
// bool on the stack and then tests it, so a && b produces PUSH_BOOL and extra
// JUMPs. Here a condition becomes jumps: each part jumps to the false branch
// (or on to the body) as soon as the answer is known. Short-circuit order is
// kept.
//
// GenerateOptimized runs the whole of part 2:
//   AstOptimizer -> OptimizingGenerator -> VerifyCode -> Peephole -> VerifyCode
// =============================================================================
#pragma once

#include "CodeGenerator.hpp"

namespace Citu {

class OptimizingGenerator : public CodeGenerator {
public:
    // Code that falls through when Node is true and jumps to FalseLabel when
    // it is false. Nothing is left on the stack.
    void GenerateCondition(const Json& Node, int FalseLabel);

protected:
    void GenerateIf(const Json& If) override;
    void GenerateWhile(const Json& While) override;
};

// The -O1 / -O2 code. Report gets {"folded", "simplified", "branches_removed",
// "jumps_threaded", "jumps_removed", "unreachable_removed", "unused_decl_removed"}.
InstructionList GenerateOptimized(const Json& Program, const std::vector<Symbol>& Symbols, int& MaxStack, Json& Report);

}  // namespace Citu
