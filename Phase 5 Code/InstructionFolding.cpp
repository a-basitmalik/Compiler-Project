// =============================================================================
// Phase 5 Code/InstructionFolding.cpp
// =============================================================================
#include "InstructionFolding.hpp"

#include <set>

#include "../Phase 4 Code/Peephole.hpp"
#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "ControlFlowGraph.hpp"

namespace Citu {

static bool IsPush(const std::string& Op) { return Op == "PUSH_INT" || Op == "PUSH_BOOL"; }

static bool IsFoldable(const std::string& Op) {
    static const std::set<std::string> Ops = {"ADD", "SUB", "MUL", "DIV", "MOD", "LT", "LE", "GT", "GE", "EQ", "NE"};
    return Ops.count(Op) > 0;
}

// The value of  Left Op Right  for two pushed constants.
static Json FoldPair(const std::string& Op, const Json& Left, const Json& Right, int Line) {
    int64_t A = Left.AsInt(), B = Right.AsInt(), Result = 0;
    bool Fits = true;
    if (Op == "ADD") Fits = CheckedAdd(A, B, Result);
    else if (Op == "SUB") Fits = CheckedSubtract(A, B, Result);
    else if (Op == "MUL") Fits = CheckedMultiply(A, B, Result);
    else if (Op == "DIV") Result = PythonTruncatedDivide(A, B);
    else if (Op == "MOD") Result = PythonTruncatedModulo(A, B);
    else if (Op == "LT") return Json(A < B);
    else if (Op == "LE") return Json(A <= B);
    else if (Op == "GT") return Json(A > B);
    else if (Op == "GE") return Json(A >= B);
    else if (Op == "EQ") return Json(A == B);
    else return Json(A != B);
    if (!Fits) throw CodegenError("Constant expression is too large (Citu ints are 32-bit)", Line, 0);
    return Json(Result);
}

InstructionList FoldInstructions(const InstructionList& Original, Json& Stats) {
    InstructionList Code = Original;
    ControlFlowGraph Graph = BuildControlFlowGraph(Code);
    std::set<int64_t> Dead;
    for (const BasicBlock& Range : Graph.Blocks) {
        std::vector<int64_t> Live;                     // pcs of this block that are still kept, in order
        for (int64_t Pc = Range.FirstPc; Pc <= Range.LastPc; ++Pc) Live.push_back(Pc);
        bool Changed = true;
        while (Changed) {
            Changed = false;
            for (size_t K = 0; K < Live.size(); ++K) {
                Json& A = Code[static_cast<size_t>(Live[K])];
                Json* B = K + 1 < Live.size() ? &Code[static_cast<size_t>(Live[K + 1])] : nullptr;
                Json* C = K + 2 < Live.size() ? &Code[static_cast<size_t>(Live[K + 2])] : nullptr;
                const std::string OpA = A["op"].AsString();
                const std::string OpB = B ? (*B)["op"].AsString() : "";
                const std::string OpC = C ? (*C)["op"].AsString() : "";

                if (C && IsPush(OpA) && IsPush(OpB) && IsFoldable(OpC)) {
                    // PUSH a, PUSH b, op  ->  PUSH (a op b)
                    if ((OpC == "DIV" || OpC == "MOD") && (*B)["value"].AsInt() == 0) continue;   // stays a runtime error
                    Json Value = FoldPair(OpC, A["value"], (*B)["value"], static_cast<int>(A["line"].AsInt()));
                    A.Set("op", Value.IsBool() ? "PUSH_BOOL" : "PUSH_INT");
                    A.Set("value", Value);
                    Dead.insert(Live[K + 1]);
                    Dead.insert(Live[K + 2]);
                    Live.erase(Live.begin() + static_cast<long>(K) + 1, Live.begin() + static_cast<long>(K) + 3);
                    AddToStat(Stats, "ir_folded");
                } else if (C && OpA == "PUSH_INT" && (OpB == "LOAD" || IsPush(OpB)) &&
                           ((A["value"].AsInt() == 0 && OpC == "ADD") || (A["value"].AsInt() == 1 && OpC == "MUL"))) {
                    // 0 + x, 1 * x  ->  x
                    Dead.insert(Live[K]);
                    Dead.insert(Live[K + 2]);
                    Live.erase(Live.begin() + static_cast<long>(K) + 2);
                    Live.erase(Live.begin() + static_cast<long>(K));
                    AddToStat(Stats, "ir_simplified");
                } else if (B && IsPush(OpA) && (OpB == "NEG" || OpB == "NOT")) {
                    // PUSH a, NEG / NOT  ->  PUSH -a / !a
                    if (OpB == "NEG") {
                        int64_t Negated = 0;
                        if (!CheckedSubtract(0, A["value"].AsInt(), Negated))
                            throw CodegenError("Constant expression is too large (Citu ints are 32-bit)",
                                               static_cast<int>(A["line"].AsInt()), 0);
                        A.Set("value", Negated);
                    } else {
                        A.Set("value", !A["value"].AsBool());
                    }
                    Dead.insert(Live[K + 1]);
                    Live.erase(Live.begin() + static_cast<long>(K) + 1);
                    AddToStat(Stats, "ir_folded");
                } else if (B && ((OpA == "PUSH_INT" && A["value"].AsInt() == 0 && (OpB == "ADD" || OpB == "SUB")) ||
                                 (OpA == "PUSH_INT" && A["value"].AsInt() == 1 && (OpB == "MUL" || OpB == "DIV")) ||
                                 (OpA == "NOT" && OpB == "NOT"))) {
                    // x + 0, x - 0, x * 1, x / 1, ! ! x  ->  x
                    Dead.insert(Live[K]);
                    Dead.insert(Live[K + 1]);
                    Live.erase(Live.begin() + static_cast<long>(K), Live.begin() + static_cast<long>(K) + 2);
                    AddToStat(Stats, "ir_simplified");
                } else if (B && OpA == "PUSH_BOOL" && OpB == "JUMP_IF_FALSE") {
                    if (A["value"].AsBool()) {             // never jumps: both go
                        Dead.insert(Live[K]);
                        Dead.insert(Live[K + 1]);
                        Live.erase(Live.begin() + static_cast<long>(K), Live.begin() + static_cast<long>(K) + 2);
                    } else {                                // always jumps: a plain JUMP
                        A = Json::Object({{"pc", Live[K]}, {"op", "JUMP"}, {"line", (*B)["line"]}, {"target", (*B)["target"]}});
                        Dead.insert(Live[K + 1]);
                        Live.erase(Live.begin() + static_cast<long>(K) + 1);
                    }
                    AddToStat(Stats, "branches_folded");
                } else {
                    continue;
                }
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

}  // namespace Citu
