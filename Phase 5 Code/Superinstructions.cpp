// =============================================================================
// Phase 5 Code/Superinstructions.cpp
// =============================================================================
#include "Superinstructions.hpp"

#include <set>

#include "../Phase 4 Code/Peephole.hpp"
#include "../Phase 4 Code/Verifier.hpp"
#include "ControlFlowGraph.hpp"

namespace Citu {

static bool IsCompare(const std::string& Op) {
    return Op == "LT" || Op == "LE" || Op == "GT" || Op == "GE" || Op == "EQ" || Op == "NE";
}
static bool IsArithmetic(const std::string& Op) {
    return Op == "ADD" || Op == "SUB" || Op == "MUL" || Op == "DIV" || Op == "MOD";
}
static bool IsImmediateCompare(const std::string& Op) {
    return Op.size() > 2 && Op.compare(Op.size() - 2, 2, "_I") == 0 && IsCompare(Op.substr(0, Op.size() - 2));
}

// The instruction that replaces the pair (A, B), or a null Json. The new
// instruction's "pc" is added last by the caller (same key order as Python).
static Json ReplacePair(const Json& A, const Json& B, Json& Stats) {
    const std::string& OpA = A["op"].AsString();
    const std::string& OpB = B["op"].AsString();
    if (OpA == "PUSH_INT" && (IsArithmetic(OpB) || IsCompare(OpB))) {
        AddToStat(Stats, "immediate_operands");
        return Json::Object({{"op", OpB + "_I"}, {"line", B["line"]}, {"value", A["value"]}});
    }
    if (OpB == "JUMP_IF_FALSE" && IsCompare(OpA)) {
        AddToStat(Stats, "compare_and_branch");
        return Json::Object({{"op", "JUMP_UNLESS"}, {"line", B["line"]}, {"cmp", OpA}, {"target", B["target"]}});
    }
    if (OpB == "JUMP_IF_FALSE" && IsImmediateCompare(OpA)) {
        AddToStat(Stats, "compare_and_branch");
        return Json::Object({{"op", "JUMP_UNLESS_I"}, {"line", B["line"]}, {"cmp", OpA.substr(0, OpA.size() - 2)},
                             {"value", A["value"]}, {"target", B["target"]}});
    }
    if (OpA == "NOT" && OpB == "JUMP_IF_FALSE") {
        AddToStat(Stats, "not_branch");
        return Json::Object({{"op", "JUMP_IF_TRUE"}, {"line", B["line"]}, {"target", B["target"]}});
    }
    if (OpA == "LOAD" && OpB == "PRINT") {
        AddToStat(Stats, "print_var");
        return Json::Object({{"op", "PRINT_VAR"}, {"line", B["line"]}, {"symbol", A["symbol"]}, {"name", A["name"]},
                             {"datatype", B["datatype"]}});
    }
    if ((OpA == "PUSH_INT" || OpA == "PUSH_BOOL") && OpB == "PRINT") {
        AddToStat(Stats, "print_constant");
        const Json& Value = A["value"];
        std::string Text = Value.IsBool() ? (Value.AsBool() ? "true" : "false") : std::to_string(Value.AsInt());
        return Json::Object({{"op", "PRINT_STR"}, {"line", B["line"]}, {"text", Text}});
    }
    return Json();
}

InstructionList MakeSuperinstructions(const InstructionList& Original, Json& Stats) {
    InstructionList Code = Original;
    ControlFlowGraph Graph = BuildControlFlowGraph(Code);
    std::set<int64_t> Dead;
    for (const BasicBlock& Range : Graph.Blocks) {
        std::vector<int64_t> Live;
        for (int64_t Pc = Range.FirstPc; Pc <= Range.LastPc; ++Pc) Live.push_back(Pc);
        bool Changed = true;
        while (Changed) {
            Changed = false;
            for (size_t K = 0; K < Live.size(); ++K) {
                Json& A = Code[static_cast<size_t>(Live[K])];
                const std::string OpA = A["op"].AsString();

                // a run of ++ / -- on the same variable
                if ((OpA == "INC" || OpA == "DEC" || OpA == "ADD_TO") && K + 1 < Live.size()) {
                    const Json& B = Code[static_cast<size_t>(Live[K + 1])];
                    const std::string& OpB = B["op"].AsString();
                    if ((OpB == "INC" || OpB == "DEC") && B["symbol"] == A["symbol"]) {
                        int64_t Start = A.Has("amount") ? A["amount"].AsInt() : (OpA == "INC" ? 1 : -1);
                        int64_t Amount = Start + (OpB == "INC" ? 1 : -1);
                        A.Set("op", "ADD_TO");
                        A.Set("amount", Amount);
                        Dead.insert(Live[K + 1]);
                        Live.erase(Live.begin() + static_cast<long>(K) + 1);
                        AddToStat(Stats, "updates_merged");
                        if (Amount == 0) {                           // x++ then x--: nothing changes
                            Dead.insert(Live[K]);
                            Live.erase(Live.begin() + static_cast<long>(K));
                        }
                        Changed = true;
                        break;
                    }
                }
                if (K + 1 >= Live.size()) continue;
                Json& B = Code[static_cast<size_t>(Live[K + 1])];
                Json Replacement = ReplacePair(A, B, Stats);
                if (Replacement.IsNull() && OpA == "LOAD" && B["op"].AsString() == "LOAD" && A["symbol"] == B["symbol"]) {
                    B = Json::Object({{"pc", Live[K + 1]}, {"op", "DUP"}, {"line", A["line"]}});   // load reuse
                    AddToStat(Stats, "loads_to_dup");
                    Changed = true;
                    break;
                }
                if (Replacement.IsNull()) continue;
                Replacement.Set("pc", A["pc"]);
                Code[static_cast<size_t>(Live[K])] = Replacement;
                Dead.insert(Live[K + 1]);
                Live.erase(Live.begin() + static_cast<long>(K) + 1);
                Changed = true;
                break;
            }
        }
    }
    if (Dead.empty()) return Code;
    std::set<int64_t> Keep;
    for (const Json& Instruction : Code)
        if (!Dead.count(Instruction["pc"].AsInt())) Keep.insert(Instruction["pc"].AsInt());
    return Renumber(Code, Keep);
}

InstructionList RunOptimizer2(const InstructionList& Code, Json& Stats) {
    for (const char* Key : {"immediate_operands", "compare_and_branch", "not_branch", "print_var", "print_constant",
                            "updates_merged", "loads_to_dup"})
        if (!Stats.Has(Key)) Stats.Set(Key, 0);
    InstructionList Out = MakeSuperinstructions(Code, Stats);
    VerifyCode(Out);
    return Out;
}

}  // namespace Citu
