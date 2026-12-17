// =============================================================================
// Phase 5 Code/DeadCodeElimination.hpp  -  liveness analysis (backward data-flow)
// =============================================================================
// Optimizer 1, step 4. A variable is live at a point when some path from
// there reads it before writing it again.
//     use(LOAD x) = {x}                 def = {}
//     use(INC x)  = {x}                 def = {x}
//     use(DECL / INPUT / STORE x) = {}  def = {x}
//     live_in(B) = use(B) U (live_out(B) - def(B)),  live_out(B) = U live_in(successors)
// An ++ or -- whose result is never read again is removed, and so is a dead
// STORE whose value is a plain PUSH or LOAD. input() is never removed.
// Stats gets dead_updates_removed.
// =============================================================================
#pragma once

#include <set>
#include <string>
#include <vector>

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

// LiveAtBlockStart (optional) receives live_in of every block, for the IDE.
InstructionList RemoveDeadUpdates(const InstructionList& Code, Json& Stats, Json* LiveAtBlockStart = nullptr);

}  // namespace Citu
