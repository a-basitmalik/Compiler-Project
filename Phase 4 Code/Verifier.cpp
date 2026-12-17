// =============================================================================
// Phase 4 Code/Verifier.cpp
// =============================================================================
#include "Verifier.hpp"

#include <algorithm>
#include <map>

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

static const std::vector<std::string> BinaryOpcodes = {"ADD", "SUB", "MUL", "DIV", "MOD", "LT",
                                                       "LE",  "GT",  "GE",  "EQ",  "NE"};

bool StackEffect(const std::string& Op, int& Pops, int& Pushes) {
    static const std::map<std::string, std::pair<int, int>> Table = [] {
        std::map<std::string, std::pair<int, int>> Effects = {
            {"DECL", {0, 0}},      {"INPUT", {0, 0}},     {"PUSH_INT", {0, 1}},     {"PUSH_BOOL", {0, 1}},
            {"LOAD", {0, 1}},      {"NEG", {1, 1}},       {"NOT", {1, 1}},          {"PRINT", {1, 0}},
            {"PRINT_STR", {0, 0}}, {"INC", {0, 0}},       {"DEC", {0, 0}},          {"STORE", {1, 0}},
            {"JUMP", {0, 0}},      {"JUMP_IF_FALSE", {1, 0}}, {"HALT", {0, 0}},
            // citu-vm-v2: superinstructions added by Optimizer 2 (Phase 5)
            {"JUMP_UNLESS", {2, 0}}, {"JUMP_UNLESS_I", {1, 0}}, {"JUMP_IF_TRUE", {1, 0}},
            {"PRINT_VAR", {0, 0}},   {"ADD_TO", {0, 0}},        {"DUP", {1, 2}},
        };
        for (const std::string& Op : BinaryOpcodes) {
            Effects[Op] = {2, 1};
            Effects[Op + "_I"] = {1, 1};             // ADD_I c ... NE_I c: right operand built in
        }
        return Effects;
    }();
    auto Found = Table.find(Op);
    if (Found == Table.end()) return false;
    Pops = Found->second.first;
    Pushes = Found->second.second;
    return true;
}

static int LineOf(const Json& Instruction) { return static_cast<int>(Instruction["line"].AsInt()); }

int VerifyCode(const InstructionList& Code) {
    if (Code.empty() || Code.back()["op"].AsString() != "HALT")
        throw CodegenError("The program must end with HALT", Code.empty() ? 0 : LineOf(Code.back()), 0);

    std::map<int64_t, int> DepthAt = {{0, 0}};
    std::vector<int64_t> WorkList = {0};
    int MaxDepth = 0;
    while (!WorkList.empty()) {
        int64_t Pc = WorkList.back();
        WorkList.pop_back();
        const Json& Instruction = Code[static_cast<size_t>(Pc)];
        const std::string& Op = Instruction["op"].AsString();
        if (Instruction["pc"].AsInt() != Pc)
            throw CodegenError("Instruction " + std::to_string(Pc) + " has pc " + std::to_string(Instruction["pc"].AsInt()),
                               LineOf(Instruction), 0);
        int Pops = 0, Pushes = 0;
        if (!StackEffect(Op, Pops, Pushes)) throw CodegenError("Unknown operation " + Op, LineOf(Instruction), 0);
        int Depth = DepthAt[Pc];
        if (Depth < Pops)
            throw CodegenError("Stack underflow at pc " + std::to_string(Pc) + " (" + Op + ")", LineOf(Instruction), 0);
        int After = Depth - Pops + Pushes;
        MaxDepth = std::max(MaxDepth, After);
        if (Op == "HALT") {
            if (After != 0)
                throw CodegenError(std::to_string(After) + " value(s) left on the stack at HALT", LineOf(Instruction), 0);
            continue;
        }
        std::vector<int64_t> Nexts;
        if (const Json* Target = Instruction.Find("target")) {   // JUMP, JUMP_IF_FALSE and the v2 jumps
            if (!(Target->IsInt() || Target->IsBool()) || Target->AsInt() < 0 ||
                Target->AsInt() >= static_cast<int64_t>(Code.size())) {
                std::string Shown = Target->IsNull() ? "None" : Target->IsInt() ? std::to_string(Target->AsInt()) : Target->Dump(0);
                throw CodegenError("Jump at pc " + std::to_string(Pc) + " goes to " + Shown + ", outside the program",
                                   LineOf(Instruction), 0);
            }
            Nexts.push_back(Target->AsInt());
        }
        if (Op != "JUMP") Nexts.push_back(Pc + 1);
        for (int64_t Next : Nexts) {
            auto Known = DepthAt.find(Next);
            if (Known != DepthAt.end()) {
                if (Known->second != After)
                    throw CodegenError("Stack depth " + std::to_string(Known->second) + " and " + std::to_string(After) +
                                           " meet at pc " + std::to_string(Next),
                                       LineOf(Code[static_cast<size_t>(Next)]), 0);
            } else {
                DepthAt[Next] = After;
                WorkList.push_back(Next);
            }
        }
    }
    return MaxDepth;
}

std::string ValueText(const Json& Value) {
    if (Value.IsBool()) return Value.AsBool() ? "True" : "False";
    if (Value.IsInt()) return std::to_string(Value.AsInt());
    if (Value.IsString()) return Value.AsString();
    if (Value.IsNull()) return "None";
    return Value.Dump(0);
}

std::string ListingText(const InstructionList& Code) {
    static const std::vector<std::string> Keys = {"symbol", "name", "datatype", "cmp", "value", "amount", "text", "target"};
    std::vector<std::string> Rows;
    for (const Json& Instruction : Code) {
        std::vector<std::string> Arguments;
        for (const std::string& Key : Keys) {
            const Json* Value = Instruction.Find(Key);
            if (!Value) continue;
            if (Key == "text") {
                std::string Escaped;
                for (char Character : Value->AsString()) {
                    if (Character == '\\') Escaped += "\\\\";
                    else if (Character == '\n') Escaped += "\\n";
                    else if (Character == '\t') Escaped += "\\t";
                    else if (Character == '"') Escaped += "\\\"";
                    else Escaped += Character;
                }
                Arguments.push_back("\"" + Escaped + "\"");
            } else if (Key == "value" && Value->IsBool()) {
                Arguments.push_back(Value->AsBool() ? "true" : "false");
            } else if (Key == "target") {
                Arguments.push_back("-> " + ValueText(*Value));
            } else {
                Arguments.push_back(ValueText(*Value));
            }
        }
        Rows.push_back(PadLeft(std::to_string(Instruction["pc"].AsInt()), 4) + "  " + PadRight(Instruction["op"].AsString(), 14) +
                       PadRight(Join(Arguments, " "), 34) + "; line " + ValueText(Instruction["line"]));
    }
    return Join(Rows, "\n");
}

}  // namespace Citu
