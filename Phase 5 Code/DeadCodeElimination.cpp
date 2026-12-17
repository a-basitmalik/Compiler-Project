// =============================================================================
// Phase 5 Code/DeadCodeElimination.cpp
// =============================================================================
#include "DeadCodeElimination.hpp"

#include "../Phase 4 Code/Peephole.hpp"
#include "ControlFlowGraph.hpp"

namespace Citu {

using VariableSet = std::set<std::string>;

static void UseAndDefine(const Json& Instruction, VariableSet& Use, VariableSet& Define) {
    Use.clear();
    Define.clear();
    const std::string& Op = Instruction["op"].AsString();
    const Json* Symbol = Instruction.Find("symbol");
    std::string Name = Symbol && Symbol->IsString() ? Symbol->AsString() : "";
    if (Op == "LOAD") Use.insert(Name);
    else if (Op == "INC" || Op == "DEC") { Use.insert(Name); Define.insert(Name); }
    else if (Op == "DECL" || Op == "INPUT" || Op == "STORE") Define.insert(Name);
}

static void Step(VariableSet& Live, const VariableSet& Use, const VariableSet& Define) {
    for (const std::string& Name : Define) Live.erase(Name);
    Live.insert(Use.begin(), Use.end());
}

static VariableSet LiveOut(const ControlFlowGraph& Graph, const std::vector<VariableSet>& LiveIn, size_t Block) {
    VariableSet Live;
    for (size_t Next : Graph.Successors[Block]) Live.insert(LiveIn[Next].begin(), LiveIn[Next].end());
    return Live;
}

InstructionList RemoveDeadUpdates(const InstructionList& Code, Json& Stats, Json* LiveAtBlockStart) {
    ControlFlowGraph Graph = BuildControlFlowGraph(Code);
    std::vector<VariableSet> LiveIn(Graph.Blocks.size());
    VariableSet Use, Define;
    bool Changed = true;
    while (Changed) {                                          // backward data-flow to a fixed point
        Changed = false;
        for (size_t Block = Graph.Blocks.size(); Block-- > 0;) {
            VariableSet Live = LiveOut(Graph, LiveIn, Block);
            for (int64_t Pc = Graph.Blocks[Block].LastPc; Pc >= Graph.Blocks[Block].FirstPc; --Pc) {
                UseAndDefine(Code[static_cast<size_t>(Pc)], Use, Define);
                Step(Live, Use, Define);
            }
            if (Live != LiveIn[Block]) {
                LiveIn[Block] = Live;
                Changed = true;
            }
        }
    }
    if (LiveAtBlockStart) {
        *LiveAtBlockStart = Json::MakeArray();
        for (size_t Block = 0; Block < Graph.Blocks.size(); ++Block) {
            Json Names = Json::MakeArray();
            for (const std::string& Name : LiveIn[Block]) Names.Push(Name);
            LiveAtBlockStart->Push(Json::Object({{"block", static_cast<int64_t>(Block)}, {"live_in", Names}}));
        }
    }

    std::set<int64_t> Dead;
    for (size_t Block = 0; Block < Graph.Blocks.size(); ++Block) {
        const BasicBlock& Range = Graph.Blocks[Block];
        VariableSet Live = LiveOut(Graph, LiveIn, Block);
        for (int64_t Pc = Range.LastPc; Pc >= Range.FirstPc; --Pc) {
            const Json& Instruction = Code[static_cast<size_t>(Pc)];
            const std::string& Op = Instruction["op"].AsString();
            if ((Op == "INC" || Op == "DEC") && !Live.count(Instruction["symbol"].AsString())) {
                Dead.insert(Pc);
                AddToStat(Stats, "dead_updates_removed");
                continue;
            }
            if (Op == "STORE" && !Live.count(Instruction["symbol"].AsString()) && Pc > Range.FirstPc) {
                const std::string& PreviousOp = Code[static_cast<size_t>(Pc - 1)]["op"].AsString();
                if (PreviousOp == "PUSH_INT" || PreviousOp == "PUSH_BOOL" || PreviousOp == "LOAD") {
                    Dead.insert(Pc);
                    Dead.insert(Pc - 1);                       // the pushed value goes with it
                    AddToStat(Stats, "dead_updates_removed");
                    Live.erase(Instruction["symbol"].AsString());
                    continue;
                }
            }
            UseAndDefine(Instruction, Use, Define);
            Step(Live, Use, Define);
        }
    }
    if (Dead.empty()) return Code;
    std::set<int64_t> Keep;
    for (const Json& Instruction : Code)
        if (!Dead.count(Instruction["pc"].AsInt())) Keep.insert(Instruction["pc"].AsInt());
    return Renumber(Code, Keep);
}

}  // namespace Citu
