// =============================================================================
// Phase 4 Code/CodeGenerator.cpp
// =============================================================================
#include "CodeGenerator.hpp"

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "Verifier.hpp"

namespace Citu {

std::string BinaryOpcode(const std::string& Operator) {
    static const std::vector<std::pair<std::string, std::string>> Table = {
        {"+", "ADD"}, {"-", "SUB"}, {"*", "MUL"}, {"/", "DIV"}, {"%", "MOD"}, {"<", "LT"},
        {"<=", "LE"}, {">", "GT"}, {">=", "GE"}, {"==", "EQ"}, {"!=", "NE"},
    };
    for (const auto& Entry : Table)
        if (Entry.first == Operator) return Entry.second;
    return "";
}

std::map<std::string, std::string> SymbolTypeMap(const std::vector<Symbol>& Symbols) {
    std::map<std::string, std::string> Types;
    for (const Symbol& Entry : Symbols) Types[Entry.SymbolId] = Entry.DataType;
    return Types;
}

InstructionList GenerateCode(const Json& Program, const std::vector<Symbol>& Symbols, int& MaxStack) {
    CodeGenerator Generator;
    Generator.SymbolTypes = SymbolTypeMap(Symbols);
    InstructionList Code = Generator.GenerateProgram(Program);
    MaxStack = VerifyCode(Code);
    return Code;
}

// ---- emitting ---------------------------------------------------------------------------
Json& CodeGenerator::Emit(const std::string& Op, const Json& Line, std::vector<Json::Field> Fields) {
    Json Instruction = Json::Object({{"pc", static_cast<int>(Code.size())}, {"op", Op}, {"line", Line}});
    for (auto& Field : Fields) Instruction.Set(Field.first, std::move(Field.second));
    Code.push_back(std::move(Instruction));
    return Code.back();
}

int CodeGenerator::NewLabel(const std::string& Hint) {
    Labels.push_back(Label{"L" + std::to_string(Labels.size() + 1) + "_" + Hint, -1});
    return static_cast<int>(Labels.size()) - 1;
}

void CodeGenerator::EmitJump(const std::string& Op, int LabelNumber, const Json& Line) {
    Emit(Op, Line, {{"target", Json()}});
    Patches.push_back({Code.size() - 1, LabelNumber});
}

void CodeGenerator::PlaceLabel(int LabelNumber) { Labels[static_cast<size_t>(LabelNumber)].Pc = static_cast<int>(Code.size()); }

void CodeGenerator::Backpatch() {
    for (const auto& Patch : Patches) {
        const Label& Target = Labels[static_cast<size_t>(Patch.second)];
        if (Target.Pc < 0)
            throw CodegenError("Label " + Target.Name + " was never placed", static_cast<int>(Code[Patch.first]["line"].AsInt()), 0);
        Code[Patch.first].Set("target", Target.Pc);
        BackpatchLog.Push(Json::Object({{"pc", static_cast<int64_t>(Patch.first)},
                                        {"op", Code[Patch.first]["op"]},
                                        {"label", Target.Name},
                                        {"target", Target.Pc},
                                        {"line", Code[Patch.first]["line"]},
                                        {"direction", Target.Pc > static_cast<int>(Patch.first) ? "forward" : "backward"}}));
    }
    Patches.clear();
}

Json CodeGenerator::LabelTable() const {
    Json Out = Json::MakeArray();
    for (const Label& Item : Labels) Out.Push(Json::Object({{"name", Item.Name}, {"pc", Item.Pc}}));
    return Out;
}

// ---- program and statements ---------------------------------------------------------------
InstructionList CodeGenerator::GenerateProgram(const Json& Program) {
    GenerateBlock(Program["body"]);
    Emit("HALT", Program["line"]);
    Backpatch();
    return Code;
}

void CodeGenerator::GenerateBlock(const Json& Block) {
    for (const Json& Statement : Block["statements"].Items()) GenerateStatement(Statement);
}

void CodeGenerator::GenerateStatement(const Json& Statement) {
    const std::string Kind = Statement["kind"].AsString();
    const Json& Line = Statement["line"];
    if (Kind == "VarDecl") {
        Emit("DECL", Line, {{"symbol", Statement["symbol_id"]}, {"name", Statement["name"]}, {"datatype", Statement["datatype"]}});
        if (Statement.Has("init")) {
            GenerateExpression(Statement["init"]);
            Emit("STORE", Line, {{"symbol", Statement["symbol_id"]}, {"name", Statement["name"]}});
        }
    } else if (Kind == "Assign") {
        GenerateExpression(Statement["value"]);
        Emit("STORE", Line, {{"symbol", Statement["symbol_id"]}, {"name", Statement["name"]}});
    } else if (Kind == "Input") {
        Emit("INPUT", Line, {{"symbol", Statement["symbol_id"]}, {"name", Statement["name"]},
                             {"datatype", SymbolTypes[Statement["symbol_id"].AsString()]}});
    } else if (Kind == "Print") {
        const Json& Value = Statement["value"];
        if (Value["kind"].AsString() == "StringLiteral") {
            Emit("PRINT_STR", Line, {{"text", Value["value"]}});
        } else {
            GenerateExpression(Value);
            Emit("PRINT", Line, {{"datatype", Value["datatype"]}});
        }
    } else if (Kind == "Update") {
        Emit(Statement["op"].AsString() == "++" ? "INC" : "DEC", Line, {{"symbol", Statement["symbol_id"]}, {"name", Statement["name"]}});
    } else if (Kind == "If") {
        GenerateIf(Statement);
    } else if (Kind == "While") {
        GenerateWhile(Statement);
    } else if (Kind == "Block") {
        GenerateBlock(Statement);
    } else {
        throw CodegenError("Cannot generate code for '" + Kind + "'", static_cast<int>(Line.AsInt()),
                           static_cast<int>(Statement["column"].AsInt()));
    }
}

//     <condition>
//     JUMP_IF_FALSE else      (or end, without magar)
//     <then block>
//     JUMP end
// else:
//     <magar block>
// end:
void CodeGenerator::GenerateIf(const Json& If) {
    const Json& Line = If["line"];
    int End = NewLabel("end_if");
    GenerateExpression(If["condition"]);
    if (If["otherwise"].IsNull()) {
        EmitJump("JUMP_IF_FALSE", End, Line);
        GenerateBlock(If["then"]);
    } else {
        int Other = NewLabel("magar");
        EmitJump("JUMP_IF_FALSE", Other, Line);
        GenerateBlock(If["then"]);
        EmitJump("JUMP", End, Line);
        PlaceLabel(Other);
        GenerateBlock(If["otherwise"]);
    }
    PlaceLabel(End);
}

// top:
//     <condition>
//     JUMP_IF_FALSE end
//     <body>
//     JUMP top
// end:
void CodeGenerator::GenerateWhile(const Json& While) {
    const Json& Line = While["line"];
    int Top = NewLabel("jab_tak");
    int End = NewLabel("end_loop");
    PlaceLabel(Top);
    GenerateExpression(While["condition"]);
    EmitJump("JUMP_IF_FALSE", End, Line);
    GenerateBlock(While["body"]);
    EmitJump("JUMP", Top, Line);
    PlaceLabel(End);
}

// ---- expressions: children first (postfix order) ------------------------------------------------
void CodeGenerator::GenerateExpression(const Json& Expression) {
    const std::string Kind = Expression["kind"].AsString();
    const Json& Line = Expression["line"];
    if (Kind == "IntLiteral") {
        Emit("PUSH_INT", Line, {{"value", Expression["value"]}});
    } else if (Kind == "BoolLiteral") {
        Emit("PUSH_BOOL", Line, {{"value", Expression["value"]}});
    } else if (Kind == "Variable") {
        Emit("LOAD", Line, {{"symbol", Expression["symbol_id"]}, {"name", Expression["name"]}});
    } else if (Kind == "Unary") {
        GenerateExpression(Expression["operand"]);
        Emit(Expression["op"].AsString() == "!" ? "NOT" : "NEG", Line);
    } else if (Kind == "Binary" && (Expression["op"].AsString() == "&&" || Expression["op"].AsString() == "||")) {
        GenerateLogical(Expression);
    } else if (Kind == "Binary") {
        GenerateExpression(Expression["left"]);
        GenerateExpression(Expression["right"]);
        Emit(BinaryOpcode(Expression["op"].AsString()), Line);
    } else {
        throw CodegenError("Cannot generate code for '" + Kind + "'", static_cast<int>(Line.AsInt()),
                           static_cast<int>(Expression["column"].AsInt()));
    }
}

// a && b                       a || b
//     <a>                          <a>
//     JUMP_IF_FALSE short          JUMP_IF_FALSE right
//     <b>                          PUSH_BOOL true
//     JUMP end                     JUMP end
// short:                       right:
//     PUSH_BOOL false              <b>
// end:                         end:
void CodeGenerator::GenerateLogical(const Json& Binary) {
    const Json& Line = Binary["line"];
    int End = NewLabel("end_logic");
    GenerateExpression(Binary["left"]);
    if (Binary["op"].AsString() == "&&") {
        int Short = NewLabel("and_false");
        EmitJump("JUMP_IF_FALSE", Short, Line);
        GenerateExpression(Binary["right"]);
        EmitJump("JUMP", End, Line);
        PlaceLabel(Short);
        Emit("PUSH_BOOL", Line, {{"value", false}});
    } else {
        int Right = NewLabel("or_right");
        EmitJump("JUMP_IF_FALSE", Right, Line);
        Emit("PUSH_BOOL", Line, {{"value", true}});
        EmitJump("JUMP", End, Line);
        PlaceLabel(Right);
        GenerateExpression(Binary["right"]);
    }
    PlaceLabel(End);
}

}  // namespace Citu
