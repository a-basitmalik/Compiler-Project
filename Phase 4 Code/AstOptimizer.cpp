// =============================================================================
// Phase 4 Code/AstOptimizer.cpp
// =============================================================================
#include "AstOptimizer.hpp"

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

Json MakeLiteral(const Json& Node, const Json& Value) {
    bool IsBoolean = Value.IsBool();
    return Json::Object({{"kind", IsBoolean ? "BoolLiteral" : "IntLiteral"},
                         {"line", Node["line"]},
                         {"column", Node["column"]},
                         {"value", Value},
                         {"datatype", IsBoolean ? "bool" : "int"}});
}

bool IsKind(const Json& Node, const char* Kind) { return Node["kind"].AsString() == Kind; }

bool IsLiteral(const Json& Node, const char* Kind, const Json& Value) { return IsKind(Node, Kind) && Node["value"] == Value; }

void AstOptimizer::Count(const char* Key) { Stats.Set(Key, Stats[Key].AsInt() + 1); }

// ---- statements ---------------------------------------------------------------------------
Json AstOptimizer::OptimizeProgram(const Json& Program) {
    Json Copy = Program;                        // Json copies are deep
    OptimizeBlock(Copy["body"]);
    return Copy;
}

void AstOptimizer::OptimizeBlock(Json& Block) {
    Json Out = Json::MakeArray();
    for (Json& Statement : Block["statements"].Items())
        for (Json& Replacement : OptimizeStatement(std::move(Statement))) Out.Push(std::move(Replacement));
    Block.Set("statements", std::move(Out));
}

std::vector<Json> AstOptimizer::OptimizeStatement(Json Statement) {
    const std::string Kind = Statement["kind"].AsString();
    if (Kind == "Print" && Statement["value"]["kind"].AsString() != "StringLiteral") {
        Statement.Set("value", OptimizeExpression(Statement["value"]));
    } else if (Kind == "Assign") {
        Statement.Set("value", OptimizeExpression(Statement["value"]));
    } else if (Kind == "VarDecl" && Statement.Has("init")) {
        Statement.Set("init", OptimizeExpression(Statement["init"]));
    } else if (Kind == "Block") {
        OptimizeBlock(Statement);
    } else if (Kind == "If") {
        Statement.Set("condition", OptimizeExpression(Statement["condition"]));
        OptimizeBlock(Statement["then"]);
        if (!Statement["otherwise"].IsNull()) OptimizeBlock(Statement["otherwise"]);
        const Json& Condition = Statement["condition"];
        if (IsKind(Condition, "BoolLiteral")) {
            Count("branches_removed");
            Json Chosen = Condition["value"].AsBool() ? Statement["then"] : Statement["otherwise"];
            // Keep the chosen branch as a block so its scope is unchanged.
            if (!Chosen.IsNull() && Chosen["statements"].Size() > 0) return {Chosen};
            return {};
        }
    } else if (Kind == "While") {
        Statement.Set("condition", OptimizeExpression(Statement["condition"]));
        OptimizeBlock(Statement["body"]);
        if (IsLiteral(Statement["condition"], "BoolLiteral", false)) {
            Count("branches_removed");
            return {};
        }
    }
    return {Statement};
}

// ---- expressions --------------------------------------------------------------------------
static Json FoldInteger(const std::string& Op, int64_t Left, int64_t Right, int Line, int Column) {
    int64_t Result = 0;
    bool Fits = true;
    if (Op == "+") Fits = CheckedAdd(Left, Right, Result);
    else if (Op == "-") Fits = CheckedSubtract(Left, Right, Result);
    else if (Op == "*") Fits = CheckedMultiply(Left, Right, Result);
    else if (Op == "/") Result = PythonTruncatedDivide(Left, Right);          // int(a / b): toward zero
    else Result = PythonTruncatedModulo(Left, Right);                         // a - b * int(a / b)
    if (!Fits) throw CodegenError("Constant expression is too large (Citu ints are 32-bit)", Line, Column);
    return Json(Result);
}

static bool Compare(const std::string& Op, int64_t Left, int64_t Right) {
    if (Op == "<") return Left < Right;
    if (Op == "<=") return Left <= Right;
    if (Op == ">") return Left > Right;
    if (Op == ">=") return Left >= Right;
    if (Op == "==") return Left == Right;
    return Left != Right;
}

Json AstOptimizer::OptimizeExpression(Json Node) {
    const std::string Kind = Node["kind"].AsString();
    if (Kind == "Unary") {
        Node.Set("operand", OptimizeExpression(Node["operand"]));
        const Json& Operand = Node["operand"];
        const std::string& Op = Node["op"].AsString();
        if (Op == "-" && IsKind(Operand, "IntLiteral")) {
            int64_t Negated = 0;
            if (!CheckedSubtract(0, Operand["value"].AsInt(), Negated))
                throw CodegenError("Constant expression is too large (Citu ints are 32-bit)",
                                   static_cast<int>(Node["line"].AsInt()), static_cast<int>(Node["column"].AsInt()));
            return Folded(Node, Json(Negated));
        }
        if (Op == "!" && IsKind(Operand, "BoolLiteral")) return Folded(Node, Json(!Operand["value"].AsBool()));
        if (IsKind(Operand, "Unary") && Operand["op"].AsString() == Op)         // - - x, ! ! x
            return Simplified(Operand["operand"]);
        return Node;
    }
    if (Kind != "Binary") return Node;

    Node.Set("left", OptimizeExpression(Node["left"]));
    Node.Set("right", OptimizeExpression(Node["right"]));
    const Json& Left = Node["left"];
    const Json& Right = Node["right"];
    const std::string Op = Node["op"].AsString();
    bool LeftInt = IsKind(Left, "IntLiteral"), RightInt = IsKind(Right, "IntLiteral");
    bool LeftBool = IsKind(Left, "BoolLiteral"), RightBool = IsKind(Right, "BoolLiteral");
    bool IsArithmetic = Op == "+" || Op == "-" || Op == "*" || Op == "/" || Op == "%";
    bool IsComparison = Op == "<" || Op == "<=" || Op == ">" || Op == ">=" || Op == "==" || Op == "!=";

    // constant folding
    if (IsArithmetic && LeftInt && RightInt) {
        if ((Op == "/" || Op == "%") && Right["value"].AsInt() == 0) return Node;     // stays a runtime error
        return Folded(Node, FoldInteger(Op, Left["value"].AsInt(), Right["value"].AsInt(),
                                        static_cast<int>(Node["line"].AsInt()), static_cast<int>(Node["column"].AsInt())));
    }
    if (IsComparison && ((LeftInt && RightInt) || (LeftBool && RightBool)))
        return Folded(Node, Json(Compare(Op, Left["value"].AsInt(), Right["value"].AsInt())));
    if (Op == "&&" && LeftBool) return Left["value"].AsBool() ? Simplified(Right) : Folded(Node, Json(false));
    if (Op == "||" && LeftBool) return Left["value"].AsBool() ? Folded(Node, Json(true)) : Simplified(Right);

    // identities that keep the other side exactly as it was
    if (Op == "&&" && RightBool && Right["value"].AsBool()) return Simplified(Left);
    if (Op == "||" && RightBool && !Right["value"].AsBool()) return Simplified(Left);
    if ((Op == "+" || Op == "-") && RightInt && Right["value"].AsInt() == 0) return Simplified(Left);
    if (Op == "+" && LeftInt && Left["value"].AsInt() == 0) return Simplified(Right);
    if ((Op == "*" || Op == "/") && RightInt && Right["value"].AsInt() == 1) return Simplified(Left);
    if (Op == "*" && LeftInt && Left["value"].AsInt() == 1) return Simplified(Right);
    const Json* LeftType = Left.Find("datatype");
    if ((Op == "==" || Op == "!=") && (LeftBool || RightBool) && LeftType && LeftType->IsString() &&
        LeftType->AsString() == "bool") {
        const Json& Literal = LeftBool ? Left : Right;
        const Json& Other = LeftBool ? Right : Left;
        bool Keep = Literal["value"].AsBool() == (Op == "==");             // b == true / b != false
        if (Keep) return Simplified(Other);
        return Simplified(Json::Object({{"kind", "Unary"}, {"op", "!"}, {"operand", Other}, {"datatype", "bool"},
                                        {"line", Node["line"]}, {"column", Node["column"]}}));
    }
    return Node;
}

Json AstOptimizer::Folded(const Json& Node, const Json& Value) {
    Count("folded");
    return MakeLiteral(Node, Value);
}

Json AstOptimizer::Simplified(Json Node) {
    Count("simplified");
    return IsKind(Node, "Unary") ? OptimizeExpression(std::move(Node)) : Node;
}

}  // namespace Citu
