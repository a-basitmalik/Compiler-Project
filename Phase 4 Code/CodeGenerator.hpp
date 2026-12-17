// =============================================================================
// Phase 4 Code/CodeGenerator.hpp  -  annotated AST into stack-machine instructions
// =============================================================================
// Phase 4, part 1. The checked AST becomes a flat list of instructions for a
// small stack machine (the citu-vm-v1 instruction set). Each instruction is
// a Json object {"pc", "op", "line", ...fields}. Variables are addressed by
// symbol ID (SY001), so two variables with the same name in different blocks
// never clash.
//
// Jumps are first emitted without a target and patched once the label's
// position is known (backpatching).
//
//    Stack effect   Operation
//    0 -> 0         DECL symbol, datatype     create the variable (0 / false)
//    0 -> 0         INPUT symbol, datatype    read a value into the variable
//    0 -> 1         PUSH_INT value / PUSH_BOOL value
//    0 -> 1         LOAD symbol
//    2 -> 1         ADD SUB MUL DIV MOD  LT LE GT GE  EQ NE
//    1 -> 1         NEG  NOT
//    1 -> 0         PRINT datatype            print the value on top of the stack
//    0 -> 0         PRINT_STR text
//    0 -> 0         INC symbol / DEC symbol
//    1 -> 0         STORE symbol              pop a value into the variable (meindalo)
//    0 -> 0         JUMP target
//    1 -> 0         JUMP_IF_FALSE target
//    0 -> 0         HALT
//
// && and || are compiled with jumps (short-circuit), so the right side is
// skipped when the left side already decides the result.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../Phase 3 Code/SemanticAnalyzer.hpp"
#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

using InstructionList = std::vector<Json>;

class CodeGenerator {
public:
    virtual ~CodeGenerator() = default;

    // symbol ID -> datatype, from the symbol table
    std::map<std::string, std::string> SymbolTypes;

    // Code for the whole program, ending with HALT, every jump patched.
    InstructionList GenerateProgram(const Json& Program);

    // What Backpatch() did, one entry per jump:
    // {"pc", "op", "label", "target", "line", "direction"} (forward / backward).
    Json BackpatchLog = Json::MakeArray();
    // Every label with the pc it was placed at: {"name", "pc"}.
    Json LabelTable() const;

protected:
    // ---- emitting
    Json& Emit(const std::string& Op, const Json& Line, std::vector<Json::Field> Fields = {});
    int NewLabel(const std::string& Hint);              // returns a label number
    void EmitJump(const std::string& Op, int Label, const Json& Line);
    void PlaceLabel(int Label);                         // the label is the next pc
    void Backpatch();

    // ---- statements
    void GenerateBlock(const Json& Block);
    void GenerateStatement(const Json& Statement);
    virtual void GenerateIf(const Json& If);
    virtual void GenerateWhile(const Json& While);

    // ---- expressions
    void GenerateExpression(const Json& Expression);
    void GenerateLogical(const Json& Binary);

    InstructionList Code;

private:
    struct Label {
        std::string Name;
        int Pc = -1;
    };
    std::vector<Label> Labels;
    std::vector<std::pair<size_t, int>> Patches;        // (instruction index, label) waiting for a pc
};

// "+" -> "ADD", ..., "!=" -> "NE"
std::string BinaryOpcode(const std::string& Operator);

// symbol ID -> datatype for every symbol in the table
std::map<std::string, std::string> SymbolTypeMap(const std::vector<Symbol>& Symbols);

// Phase 4 part 1 (-O0): plain code generation, then VerifyCode.
// Returns the instructions; MaxStack receives the verifier's result.
InstructionList GenerateCode(const Json& Program, const std::vector<Symbol>& Symbols, int& MaxStack);

}  // namespace Citu
