// =============================================================================
// Phase 5 Code/Optimizer1.hpp  -  machine-independent optimization (-O2)
// =============================================================================
// Uses only facts about the program (which values variables hold, which
// values are still needed), never facts about the stack machine, so the same
// analysis would work for any target. One round is:
//
//   PropagateConstants -> FoldInstructions -> RemoveDeadUpdates -> Peephole -> VerifyCode
//
// and rounds repeat until the code stops changing.
// Stats keys, in order: constants_propagated, ir_folded, ir_simplified,
// branches_folded, dead_updates_removed, jumps_threaded, jumps_removed,
// unreachable_removed, unused_decl_removed.
// =============================================================================
#pragma once

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

InstructionList RunOptimizer1(InstructionList Code, Json& Stats);

}  // namespace Citu
