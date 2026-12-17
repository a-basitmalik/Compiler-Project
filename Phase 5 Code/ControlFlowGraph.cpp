// =============================================================================
// Phase 5 Code/ControlFlowGraph.cpp
// =============================================================================
#include "ControlFlowGraph.hpp"

#include <map>
#include <set>

namespace Citu {

ControlFlowGraph BuildControlFlowGraph(const InstructionList& Code) {
    const int64_t Count = static_cast<int64_t>(Code.size());
    std::set<int64_t> Leaders = {0};
    for (const Json& Instruction : Code) {
        if (Instruction.Has("target")) {
            Leaders.insert(Instruction["target"].AsInt());
            Leaders.insert(Instruction["pc"].AsInt() + 1);
        }
        if (Instruction["op"].AsString() == "HALT") Leaders.insert(Instruction["pc"].AsInt() + 1);
    }
    std::vector<int64_t> Starts;
    for (int64_t Pc : Leaders)
        if (Pc < Count) Starts.push_back(Pc);

    ControlFlowGraph Graph;
    std::map<int64_t, size_t> BlockAt;
    for (size_t Index = 0; Index < Starts.size(); ++Index) {
        int64_t End = (Index + 1 < Starts.size() ? Starts[Index + 1] : Count) - 1;
        Graph.Blocks.push_back({Starts[Index], End});
        BlockAt[Starts[Index]] = Index;
    }
    Graph.Successors.resize(Graph.Blocks.size());
    Graph.Predecessors.resize(Graph.Blocks.size());
    for (size_t Index = 0; Index < Graph.Blocks.size(); ++Index) {
        const Json& Last = Code[static_cast<size_t>(Graph.Blocks[Index].LastPc)];
        const std::string& Op = Last["op"].AsString();
        if (Last.Has("target")) Graph.Successors[Index].push_back(BlockAt[Last["target"].AsInt()]);
        if (Op != "JUMP" && Op != "HALT" && Index + 1 < Graph.Blocks.size()) Graph.Successors[Index].push_back(Index + 1);
    }
    for (size_t Index = 0; Index < Graph.Blocks.size(); ++Index)
        for (size_t Next : Graph.Successors[Index]) Graph.Predecessors[Next].push_back(Index);
    return Graph;
}

Json ControlFlowGraph::ToJson(const InstructionList& Code) const {
    Json Out = Json::MakeArray();
    for (size_t Index = 0; Index < Blocks.size(); ++Index) {
        Json Pcs = Json::MakeArray();
        for (int64_t Pc = Blocks[Index].FirstPc; Pc <= Blocks[Index].LastPc; ++Pc) Pcs.Push(Code[static_cast<size_t>(Pc)]);
        Json Next = Json::MakeArray(), Previous = Json::MakeArray();
        for (size_t Target : Successors[Index]) Next.Push(static_cast<int64_t>(Target));
        for (size_t Source : Predecessors[Index]) Previous.Push(static_cast<int64_t>(Source));
        Out.Push(Json::Object({{"block", static_cast<int64_t>(Index)},
                               {"first_pc", Blocks[Index].FirstPc},
                               {"last_pc", Blocks[Index].LastPc},
                               {"instructions", Pcs},
                               {"successors", Next},
                               {"predecessors", Previous}}));
    }
    return Out;
}

}  // namespace Citu
