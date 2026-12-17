// =============================================================================
// Phase 5 Code/Optimizer1.cpp
// =============================================================================
#include "Optimizer1.hpp"

#include "../Phase 4 Code/Peephole.hpp"
#include "../Phase 4 Code/Verifier.hpp"
#include "ConstantPropagation.hpp"
#include "DeadCodeElimination.hpp"
#include "InstructionFolding.hpp"

namespace Citu {

// (op, value, symbol, target) of every instruction: when these stop changing
// the optimizer has reached its fixed point.
static std::vector<Json> Fingerprint(const InstructionList& Code) {
    std::vector<Json> Out;
    for (const Json& Instruction : Code) {
        auto Field = [&](const char* Key) { const Json* Value = Instruction.Find(Key); return Value ? *Value : Json(); };
        Out.push_back(Json::Array({Instruction["op"], Field("value"), Field("symbol"), Field("target")}));
    }
    return Out;
}

InstructionList RunOptimizer1(InstructionList Code, Json& Stats) {
    for (const char* Key : {"constants_propagated", "ir_folded", "ir_simplified", "branches_folded", "dead_updates_removed",
                            "jumps_threaded", "jumps_removed", "unreachable_removed", "unused_decl_removed"})
        if (!Stats.Has(Key)) Stats.Set(Key, 0);
    while (true) {
        std::vector<Json> Before = Fingerprint(Code);
        Code = PropagateConstants(Code, Stats);
        Code = FoldInstructions(Code, Stats);
        Code = RemoveDeadUpdates(Code, Stats);
        Code = Peephole(Code, Stats);
        VerifyCode(Code);
        if (Fingerprint(Code) == Before) return Code;
    }
}

}  // namespace Citu
