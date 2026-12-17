// =============================================================================
// Phase 4 Code/Peephole.cpp
// =============================================================================
#include "Peephole.hpp"

#include <map>

namespace Citu {

void AddToStat(Json& Stats, const std::string& Key, int64_t Amount) {
    Stats.Set(Key, (Stats.Has(Key) ? Stats[Key].AsInt() : 0) + Amount);
}

InstructionList Renumber(const InstructionList& Code, const std::set<int64_t>& Keep) {
    std::map<int64_t, int64_t> NewPc;
    int64_t Next = 0;
    for (const Json& Instruction : Code) {
        NewPc[Instruction["pc"].AsInt()] = Next;
        if (Keep.count(Instruction["pc"].AsInt())) Next++;
    }
    NewPc[static_cast<int64_t>(Code.size())] = Next;
    InstructionList Out;
    for (const Json& Instruction : Code) {
        if (!Keep.count(Instruction["pc"].AsInt())) continue;
        Json Moved = Instruction;
        Moved.Set("pc", NewPc[Instruction["pc"].AsInt()]);
        if (Moved.Has("target")) Moved.Set("target", NewPc[Moved["target"].AsInt()]);
        Out.push_back(std::move(Moved));
    }
    return Out;
}

static bool IsPhaseFourJump(const std::string& Op) { return Op == "JUMP" || Op == "JUMP_IF_FALSE"; }

InstructionList Peephole(InstructionList Code, Json& Stats) {
    bool Changed = true;
    while (Changed) {
        Changed = false;

        // 1. thread jumps through unconditional JUMPs
        for (Json& Instruction : Code) {
            if (!IsPhaseFourJump(Instruction["op"].AsString())) continue;
            std::set<int64_t> Seen;
            int64_t Target = Instruction["target"].AsInt();
            while (Code[static_cast<size_t>(Target)]["op"].AsString() == "JUMP" && !Seen.count(Target) &&
                   Code[static_cast<size_t>(Target)]["target"].AsInt() != Target) {
                Seen.insert(Target);
                Target = Code[static_cast<size_t>(Target)]["target"].AsInt();
            }
            if (Target != Instruction["target"].AsInt()) {
                Instruction.Set("target", Target);
                AddToStat(Stats, "jumps_threaded");
                Changed = true;
            }
        }

        // 2. which instructions can be reached from pc 0
        const int64_t Count = static_cast<int64_t>(Code.size());
        std::set<int64_t> Reachable;
        std::vector<int64_t> WorkList = {0};
        while (!WorkList.empty()) {
            int64_t Pc = WorkList.back();
            WorkList.pop_back();
            if (Reachable.count(Pc) || Pc >= Count) continue;
            Reachable.insert(Pc);
            const std::string& Op = Code[static_cast<size_t>(Pc)]["op"].AsString();
            if (IsPhaseFourJump(Op)) WorkList.push_back(Code[static_cast<size_t>(Pc)]["target"].AsInt());
            if (Op != "JUMP" && Op != "HALT") WorkList.push_back(Pc + 1);
        }

        // 3. drop unreachable code and JUMPs to the very next instruction
        std::set<int64_t> Keep = {Count - 1};             // HALT stays, even after an endless loop
        for (const Json& Instruction : Code) {
            int64_t Pc = Instruction["pc"].AsInt();
            if (Pc == Count - 1) continue;
            if (!Reachable.count(Pc)) {
                AddToStat(Stats, "unreachable_removed");
                continue;
            }
            if (Instruction["op"].AsString() == "JUMP" && Instruction["target"].AsInt() == Pc + 1) {
                AddToStat(Stats, "jumps_removed");
                continue;
            }
            Keep.insert(Pc);
        }

        // 4. declarations of variables that nothing reads or writes
        std::set<std::string> Used;
        for (const Json& Instruction : Code)
            if (Keep.count(Instruction["pc"].AsInt()) && Instruction["op"].AsString() != "DECL" && Instruction.Has("symbol"))
                Used.insert(Instruction["symbol"].AsString());
        for (const Json& Instruction : Code) {
            if (Keep.count(Instruction["pc"].AsInt()) && Instruction["op"].AsString() == "DECL" &&
                !Used.count(Instruction["symbol"].AsString())) {
                Keep.erase(Instruction["pc"].AsInt());
                AddToStat(Stats, "unused_decl_removed");
            }
        }

        if (Keep.size() != Code.size()) {
            Code = Renumber(Code, Keep);
            Changed = true;
        }
    }
    return Code;
}

}  // namespace Citu
