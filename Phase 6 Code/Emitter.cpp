// =============================================================================
// Phase 6 Code/Emitter.cpp
// =============================================================================
#include "Emitter.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

#include "../Phase 4 Code/Verifier.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

static bool IsBinaryOp(const std::string& Op) {
    static const std::set<std::string> Ops = {"ADD", "SUB", "MUL", "DIV", "MOD", "LT", "LE", "GT", "GE", "EQ", "NE"};
    return Ops.count(Op) > 0;
}

static std::string RuntimeRoutine(const std::string& Op, const std::string& DataType) {
    if (Op == "PRINT") return DataType == "bool" ? "__citu_print_bool" : "__citu_print_int";
    return DataType == "bool" ? "__citu_read_bool" : "__citu_read_int";
}

std::string EscapeAsciz(const std::string& Text) {
    std::string Out;
    for (unsigned char Byte : Text) {
        if (Byte == '"' || Byte == '\\') Out += std::string("\\") + static_cast<char>(Byte);
        else if (Byte >= 32 && Byte < 127) Out += static_cast<char>(Byte);
        else Out += "\\x" + Hex(Byte, 2);
    }
    return Out;
}

std::string EmitAssembly(const InstructionList& Code, const std::string& SourceName, const Json& Variables) {
    std::set<int64_t> Targets;
    for (const Json& Instruction : Code)
        if (Instruction.Has("target")) Targets.insert(Instruction["target"].AsInt());

    std::vector<std::pair<std::string, std::string>> Strings;   // text -> label, in first-use order
    std::vector<std::string> UsedSymbols, UsedRoutines;
    std::map<std::string, std::string> Names;
    if (Variables.IsArray())
        for (const Json& Variable : Variables.Items()) Names[Variable["symbol_id"].AsString()] = Variable["name"].AsString();

    auto Variable = [&](const Json& Symbol) {
        const std::string& Id = Symbol.AsString();
        if (std::find(UsedSymbols.begin(), UsedSymbols.end(), Id) == UsedSymbols.end()) UsedSymbols.push_back(Id);
        return "v_" + Id;
    };
    auto Call = [&](const std::string& Routine) {
        if (std::find(UsedRoutines.begin(), UsedRoutines.end(), Routine) == UsedRoutines.end()) UsedRoutines.push_back(Routine);
        return "CALL " + Routine;
    };
    auto StringLabel = [&](const std::string& Text) {
        for (const auto& Entry : Strings)
            if (Entry.first == Text) return Entry.second;
        Strings.push_back({Text, "str_" + std::to_string(Strings.size())});
        return Strings.back().second;
    };

    std::vector<std::string> Body;
    for (const Json& Instruction : Code) {
        int64_t Pc = Instruction["pc"].AsInt();
        const std::string Op = Instruction["op"].AsString();
        if (Targets.count(Pc)) Body.push_back("L_" + std::to_string(Pc) + ":");
        std::string Note = "    ; " + PadLeft(std::to_string(Pc), 3) + ": " + Op;
        const Json* Line = Instruction.Find("line");
        if (Line && Line->AsBool()) Note += " (line " + ValueText(*Line) + ")";
        auto Target = [&]() { return "L_" + ValueText(Instruction["target"]); };

        std::vector<std::string> Lines;
        if (Op == "DECL") {
            Lines = {"PUSH 0", "STORE " + Variable(Instruction["symbol"])};
        } else if (Op == "INPUT") {
            Lines = {Call(RuntimeRoutine("INPUT", Instruction["datatype"].AsString())), "STORE " + Variable(Instruction["symbol"])};
        } else if (Op == "PUSH_INT") {
            Lines = {"PUSH " + ValueText(Instruction["value"])};
        } else if (Op == "PUSH_BOOL") {
            Lines = {std::string("PUSH ") + (Instruction["value"].AsBool() ? "1" : "0")};
        } else if (Op == "LOAD") {
            Lines = {"LOAD " + Variable(Instruction["symbol"])};
        } else if (IsBinaryOp(Op) || Op == "NEG" || Op == "NOT" || Op == "DUP") {
            Lines = {Op};
        } else if (Op.size() > 2 && EndsWith(Op, "_I") && IsBinaryOp(Op.substr(0, Op.size() - 2))) {
            Lines = {"PUSH " + ValueText(Instruction["value"]), Op.substr(0, Op.size() - 2)};
        } else if (Op == "PRINT") {
            Lines = {Call(RuntimeRoutine("PRINT", Instruction["datatype"].AsString()))};
        } else if (Op == "PRINT_VAR") {
            Lines = {"LOAD " + Variable(Instruction["symbol"]), Call(RuntimeRoutine("PRINT", Instruction["datatype"].AsString()))};
        } else if (Op == "PRINT_STR") {
            Lines = {"PUSH " + StringLabel(Instruction["text"].AsString()), Call("__citu_print_str")};
        } else if (Op == "STORE") {
            Lines = {"STORE " + Variable(Instruction["symbol"])};
        } else if (Op == "INC" || Op == "DEC" || Op == "ADD_TO") {
            std::string Amount = Op == "INC" ? "1" : Op == "DEC" ? "-1" : ValueText(Instruction["amount"]);
            Lines = {"ADDM " + Variable(Instruction["symbol"]) + ", " + Amount};
        } else if (Op == "JUMP") {
            Lines = {"JMP " + Target()};
        } else if (Op == "JUMP_IF_FALSE") {
            Lines = {"JZ " + Target()};
        } else if (Op == "JUMP_IF_TRUE") {
            Lines = {"JNZ " + Target()};
        } else if (Op == "JUMP_UNLESS") {
            Lines = {Instruction["cmp"].AsString(), "JZ " + Target()};
        } else if (Op == "JUMP_UNLESS_I") {
            Lines = {"PUSH " + ValueText(Instruction["value"]), Instruction["cmp"].AsString(), "JZ " + Target()};
        } else if (Op == "HALT") {
            Lines = {"RET"};
        } else {
            throw std::runtime_error("emitter: unknown IR instruction " + Op);
        }
        for (size_t Index = 0; Index < Lines.size(); ++Index)
            Body.push_back(RightStrip("        " + PadRight(Lines[Index], 28) + (Index == 0 ? Note : "")));
    }

    std::vector<std::string> Out = {"; CVM assembly for " + SourceName + ", generated by the Citu compiler (Phase 6)",
                                    "        .text", "        .global main"};
    if (!UsedRoutines.empty()) Out.push_back("        .extern " + Join(UsedRoutines, ", "));
    Out.push_back("main:");
    Out.insert(Out.end(), Body.begin(), Body.end());
    if (!Strings.empty()) {
        Out.push_back("");
        Out.push_back("        .rodata");
        for (const auto& Entry : Strings) Out.push_back(Entry.second + ": .asciz \"" + EscapeAsciz(Entry.first) + "\"");
    }
    if (!UsedSymbols.empty()) {
        Out.push_back("");
        Out.push_back("        .bss");
        for (const std::string& Id : UsedSymbols) {
            auto Found = Names.find(Id);
            Out.push_back("v_" + Id + ": .space 4" + (Found != Names.end() ? "                ; " + Found->second : ""));
        }
    }
    return Join(Out, "\n") + "\n";
}

}  // namespace Citu
