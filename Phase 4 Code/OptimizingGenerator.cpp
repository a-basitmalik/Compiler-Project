// =============================================================================
// Phase 4 Code/OptimizingGenerator.cpp
// =============================================================================
#include "OptimizingGenerator.hpp"

#include "AstOptimizer.hpp"
#include "Peephole.hpp"
#include "Verifier.hpp"

namespace Citu {

void OptimizingGenerator::GenerateIf(const Json& If) {
    const Json& Line = If["line"];
    int End = NewLabel("end_if");
    if (If["otherwise"].IsNull()) {
        GenerateCondition(If["condition"], End);
        GenerateBlock(If["then"]);
    } else {
        int Other = NewLabel("magar");
        GenerateCondition(If["condition"], Other);
        GenerateBlock(If["then"]);
        EmitJump("JUMP", End, Line);
        PlaceLabel(Other);
        GenerateBlock(If["otherwise"]);
    }
    PlaceLabel(End);
}

void OptimizingGenerator::GenerateWhile(const Json& While) {
    const Json& Line = While["line"];
    int Top = NewLabel("jab_tak");
    int End = NewLabel("end_loop");
    PlaceLabel(Top);
    GenerateCondition(While["condition"], End);
    GenerateBlock(While["body"]);
    EmitJump("JUMP", Top, Line);
    PlaceLabel(End);
}

void OptimizingGenerator::GenerateCondition(const Json& Node, int FalseLabel) {
    const Json& Line = Node["line"];
    if (IsKind(Node, "BoolLiteral")) {
        if (!Node["value"].AsBool()) EmitJump("JUMP", FalseLabel, Line);         // true: just fall through
    } else if (IsKind(Node, "Binary") && Node["op"].AsString() == "&&") {
        GenerateCondition(Node["left"], FalseLabel);
        GenerateCondition(Node["right"], FalseLabel);
    } else if (IsKind(Node, "Binary") && Node["op"].AsString() == "||") {
        int TryRight = NewLabel("or_right");
        int TrueLabel = NewLabel("or_true");
        GenerateCondition(Node["left"], TryRight);
        EmitJump("JUMP", TrueLabel, Line);
        PlaceLabel(TryRight);
        GenerateCondition(Node["right"], FalseLabel);
        PlaceLabel(TrueLabel);
    } else {
        GenerateExpression(Node);
        EmitJump("JUMP_IF_FALSE", FalseLabel, Line);
    }
}

InstructionList GenerateOptimized(const Json& Program, const std::vector<Symbol>& Symbols, int& MaxStack, Json& Report) {
    Report = Json::Object({{"folded", 0}, {"simplified", 0}, {"branches_removed", 0}, {"jumps_threaded", 0},
                           {"jumps_removed", 0}, {"unreachable_removed", 0}, {"unused_decl_removed", 0}});
    AstOptimizer TreeOptimizer;
    Json Tree = TreeOptimizer.OptimizeProgram(Program);
    for (const auto& Stat : TreeOptimizer.Stats.Fields()) Report.Set(Stat.first, Stat.second);

    OptimizingGenerator Generator;
    Generator.SymbolTypes = SymbolTypeMap(Symbols);
    InstructionList Code = Generator.GenerateProgram(Tree);
    VerifyCode(Code);
    Code = Peephole(Code, Report);
    MaxStack = VerifyCode(Code);
    return Code;
}

}  // namespace Citu
