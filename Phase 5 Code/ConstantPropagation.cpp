// =============================================================================
// Phase 5 Code/ConstantPropagation.cpp
// =============================================================================
#include "ConstantPropagation.hpp"

#include <optional>
#include <set>

#include "../Phase 4 Code/Peephole.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "ControlFlowGraph.hpp"

namespace Citu {

ConstantValue ConstantValue::FromJson(const Json& Literal) {
    if (Literal.IsBool()) return {State::Bool, Literal.AsBool() ? 1 : 0};
    return {State::Int, Literal.AsInt()};
}

Json ConstantValue::ToJson() const {
    if (Kind == State::Bool) return Json(Value != 0);
    if (Kind == State::Int) return Json(Value);
    if (Kind == State::NotConstant) return Json("NAC");
    return Json();
}

static ConstantValue FactOf(const VariableFacts& Facts, const std::string& Symbol) {
    auto Found = Facts.find(Symbol);
    return Found == Facts.end() ? ConstantValue::NotConstant() : Found->second;
}

void TransferInstruction(const Json& Instruction, VariableFacts& Facts, const Json* Previous) {
    const std::string& Op = Instruction["op"].AsString();
    if (Op == "DECL") {
        bool IsBool = Instruction["datatype"].AsString() == "bool";
        Facts[Instruction["symbol"].AsString()] = {IsBool ? ConstantValue::State::Bool : ConstantValue::State::Int, 0};
    } else if (Op == "INPUT") {
        Facts[Instruction["symbol"].AsString()] = ConstantValue::NotConstant();
    } else if (Op == "INC" || Op == "DEC") {
        ConstantValue Current = FactOf(Facts, Instruction["symbol"].AsString());
        int64_t Updated = 0;
        if (Current.IsKnown() && CheckedAdd(Current.Value, Op == "INC" ? 1 : -1, Updated))
            Facts[Instruction["symbol"].AsString()] = {ConstantValue::State::Int, Updated};
        else
            Facts[Instruction["symbol"].AsString()] = ConstantValue::NotConstant();
    } else if (Op == "STORE") {
        bool Known = Previous && ((*Previous)["op"].AsString() == "PUSH_INT" || (*Previous)["op"].AsString() == "PUSH_BOOL");
        Facts[Instruction["symbol"].AsString()] = Known ? ConstantValue::FromJson((*Previous)["value"]) : ConstantValue::NotConstant();
    }
}

// Join the facts of two incoming paths. A variable missing from a path is not
// declared there yet, so that path says nothing about it.
static VariableFacts Meet(const VariableFacts& First, const VariableFacts& Second) {
    VariableFacts Out = First;
    for (const auto& Fact : Second) {
        auto Found = Out.find(Fact.first);
        if (Found == Out.end()) Out[Fact.first] = Fact.second;
        else if (!(Found->second == Fact.second)) Found->second = ConstantValue::NotConstant();
    }
    return Out;
}

static bool SameFacts(const VariableFacts& Left, const VariableFacts& Right) {
    std::set<std::string> Keys;
    for (const auto& Fact : Left) Keys.insert(Fact.first);
    for (const auto& Fact : Right) Keys.insert(Fact.first);
    for (const std::string& Key : Keys) {
        auto L = Left.find(Key), R = Right.find(Key);
        ConstantValue LeftValue = L == Left.end() ? ConstantValue{} : L->second;
        ConstantValue RightValue = R == Right.end() ? ConstantValue{} : R->second;
        if (!(LeftValue == RightValue)) return false;
    }
    return true;
}

InstructionList PropagateConstants(const InstructionList& Original, Json& Stats, Json* FactsAtBlockStart) {
    ControlFlowGraph Graph = BuildControlFlowGraph(Original);
    std::vector<std::optional<VariableFacts>> StateIn(Graph.Blocks.size());
    StateIn[0] = VariableFacts{};
    std::vector<size_t> WorkList = {0};
    while (!WorkList.empty()) {                                  // forward data-flow to a fixed point
        size_t Block = WorkList.back();
        WorkList.pop_back();
        VariableFacts State = *StateIn[Block];
        const BasicBlock& Range = Graph.Blocks[Block];
        for (int64_t Pc = Range.FirstPc; Pc <= Range.LastPc; ++Pc)
            TransferInstruction(Original[static_cast<size_t>(Pc)], State,
                                Pc > Range.FirstPc ? &Original[static_cast<size_t>(Pc - 1)] : nullptr);
        for (size_t Next : Graph.Successors[Block]) {
            VariableFacts New = StateIn[Next] ? Meet(*StateIn[Next], State) : State;
            if (!StateIn[Next] || !SameFacts(New, *StateIn[Next])) {
                StateIn[Next] = New;
                WorkList.push_back(Next);
            }
        }
    }

    if (FactsAtBlockStart) {
        *FactsAtBlockStart = Json::MakeArray();
        for (size_t Block = 0; Block < Graph.Blocks.size(); ++Block) {
            Json Facts = Json::MakeObject();
            if (StateIn[Block])
                for (const auto& Fact : *StateIn[Block]) Facts.Set(Fact.first, Fact.second.ToJson());
            FactsAtBlockStart->Push(Json::Object({{"block", static_cast<int64_t>(Block)},
                                                  {"reachable", StateIn[Block].has_value()},
                                                  {"facts", Facts}}));
        }
    }

    InstructionList Code = Original;
    for (size_t Block = 0; Block < Graph.Blocks.size(); ++Block) {
        if (!StateIn[Block]) continue;                           // unreachable: the peephole pass removes it
        VariableFacts State = *StateIn[Block];
        const BasicBlock& Range = Graph.Blocks[Block];
        for (int64_t Pc = Range.FirstPc; Pc <= Range.LastPc; ++Pc) {
            Json& Instruction = Code[static_cast<size_t>(Pc)];
            if (Instruction["op"].AsString() == "LOAD") {
                ConstantValue Value = FactOf(State, Instruction["symbol"].AsString());
                if (Value.IsKnown()) {
                    Instruction = Json::Object({{"pc", Pc},
                                                {"op", Value.Kind == ConstantValue::State::Bool ? "PUSH_BOOL" : "PUSH_INT"},
                                                {"line", Instruction["line"]},
                                                {"value", Value.ToJson()}});
                    AddToStat(Stats, "constants_propagated");
                }
            }
            TransferInstruction(Instruction, State, Pc > Range.FirstPc ? &Code[static_cast<size_t>(Pc - 1)] : nullptr);
        }
    }
    return Code;
}

}  // namespace Citu
