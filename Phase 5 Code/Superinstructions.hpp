// =============================================================================
// Phase 5 Code/Superinstructions.hpp  -  Optimizer 2, steps 2 and 3 (-O3, citu-vm-v2)
// =============================================================================
// Every instruction costs the machine one dispatch, so common pairs become
// one instruction:
//     PUSH_INT c, ADD            ->  ADD_I c        (also SUB MUL DIV MOD and the comparisons)
//     LT, JUMP_IF_FALSE t        ->  JUMP_UNLESS LT t           (compare and branch)
//     LT_I c, JUMP_IF_FALSE t    ->  JUMP_UNLESS_I LT c t
//     NOT, JUMP_IF_FALSE t       ->  JUMP_IF_TRUE t
//     LOAD x, PRINT              ->  PRINT_VAR x
//     PUSH_INT 5, PRINT          ->  PRINT_STR "5"
//     INC x, INC x, INC x        ->  ADD_TO x 3     (a run of ++ / --)
// and load reuse:  LOAD x, LOAD x  ->  LOAD x, DUP
// All rewrites stay inside one basic block, so no jump lands in the middle
// of a superinstruction.
// Stats keys: immediate_operands, compare_and_branch, not_branch, print_var,
// print_constant, updates_merged, loads_to_dup.
// =============================================================================
#pragma once

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

InstructionList MakeSuperinstructions(const InstructionList& Code, Json& Stats);

// Superinstructions followed by VerifyCode (Python optimizer2.optimize).
InstructionList RunOptimizer2(const InstructionList& Code, Json& Stats);

}  // namespace Citu
