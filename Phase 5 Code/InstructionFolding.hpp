// =============================================================================
// Phase 5 Code/InstructionFolding.hpp  -  folding on the instruction list
// =============================================================================
// Optimizer 1, step 3. After constants have been propagated, inside each
// basic block:
//   PUSH a, PUSH b, ADD           ->  PUSH (a + b)        (all binary ops)
//   PUSH 0, x, ADD / PUSH 1, x, MUL                       ->  x
//   x, PUSH 0, ADD|SUB / x, PUSH 1, MUL|DIV / NOT, NOT    ->  x
//   PUSH a, NEG / PUSH a, NOT     ->  PUSH (-a) / PUSH (!a)
//   PUSH_BOOL true,  JUMP_IF_FALSE t  ->  (nothing)
//   PUSH_BOOL false, JUMP_IF_FALSE t  ->  JUMP t
// A division whose divisor is 0 is never folded (it stays a runtime error).
// Stats gets ir_folded, ir_simplified, branches_folded.
// =============================================================================
#pragma once

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

InstructionList FoldInstructions(const InstructionList& Code, Json& Stats);

}  // namespace Citu
