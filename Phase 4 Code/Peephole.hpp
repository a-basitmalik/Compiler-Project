// =============================================================================
// Phase 4 Code/Peephole.hpp  -  small clean-ups on the instruction list
// =============================================================================
// Phase 4, part 2, pass 3. Repeated until nothing changes:
//   1. jump threading:     a jump to a JUMP goes straight to its target
//   2. unreachable code:   instructions no path can reach are removed
//   3. jump to next pc:    a JUMP to the very next instruction is removed
//   4. unused variables:   a DECL of a variable nothing reads or writes is removed
// HALT is always kept, even after an endless loop.
// =============================================================================
#pragma once

#include <set>

#include "CodeGenerator.hpp"

namespace Citu {

// Adds +1 to Stats[Key] (an object of counters).
void AddToStat(Json& Stats, const std::string& Key, int64_t Amount = 1);

// Keeps the instructions whose pc is in Keep, renumbers them and moves every
// jump target to the new pc of the next kept instruction.
InstructionList Renumber(const InstructionList& Code, const std::set<int64_t>& Keep);

// Stats gets jumps_threaded, jumps_removed, unreachable_removed, unused_decl_removed.
InstructionList Peephole(InstructionList Code, Json& Stats);

}  // namespace Citu
