// =============================================================================
// Phase 3 Code/SemanticAnalyzer.cpp
// =============================================================================
#include "SemanticAnalyzer.hpp"

#include <cstdio>

#include "../Phase 1 Code/Shared/CituError.hpp"

namespace Citu {

namespace {
bool IsArithmetic(const std::string& Op) { return Op == "+" || Op == "-" || Op == "*" || Op == "/" || Op == "%"; }
bool IsRelational(const std::string& Op) { return Op == "<" || Op == "<=" || Op == ">" || Op == ">="; }
bool IsEquality(const std::string& Op) { return Op == "==" || Op == "!="; }
bool IsLogical(const std::string& Op) { return Op == "&&" || Op == "||"; }
int LineOf(const Json& Node) { return static_cast<int>(Node["line"].AsInt()); }
int ColumnOf(const Json& Node) { return static_cast<int>(Node["column"].AsInt()); }
}  // namespace

Json Symbol::ToJson() const {
    return Json::Object({{"symbol_id", SymbolId},
                         {"name", Name},
                         {"datatype", DataType},
                         {"scope_id", ScopeId},
                         {"declared_at", Json::Object({{"line", Line}, {"column", Column}})},
                         {"uses", Uses}});
}

void SemanticAnalyzer::Log(const Json& Node, const std::string& Check, const std::string& Result) {
    CheckLog.Push(Json::Object({{"line", Node["line"]}, {"column", Node["column"]}, {"check", Check}, {"result", Result}}));
}

// ---- scopes -------------------------------------------------------------------------
void SemanticAnalyzer::PushScope(const std::string& ScopeId) {
    Json Parent = ScopeStack.empty() ? Json() : Json(ScopeStack.back().first);
    Scopes.Push(Json::Object({{"scope_id", ScopeId}, {"parent", Parent}, {"depth", static_cast<int>(ScopeStack.size())}}));
    ScopeStack.push_back({ScopeId, {}});
}

void SemanticAnalyzer::PopScope() { ScopeStack.pop_back(); }

Symbol& SemanticAnalyzer::Declare(const Json& Declaration) {
    auto& Names = ScopeStack.back().second;
    const std::string& Name = Declaration["name"].AsString();
    auto Existing = Names.find(Name);
    if (Existing != Names.end()) {
        throw SemanticError("Variable '" + Name + "' is already declared in this block (line " +
                                std::to_string(Symbols[Existing->second].Line) + ")",
                            LineOf(Declaration), ColumnOf(Declaration));
    }
    char Id[16];
    std::snprintf(Id, sizeof Id, "SY%03d", static_cast<int>(Symbols.size()) + 1);
    Symbol NewSymbol;
    NewSymbol.SymbolId = Id;
    NewSymbol.Name = Name;
    NewSymbol.DataType = Declaration["datatype"].AsString();
    NewSymbol.ScopeId = ScopeStack.back().first;
    NewSymbol.Line = LineOf(Declaration);
    NewSymbol.Column = ColumnOf(Declaration);
    Names[Name] = Symbols.size();
    Symbols.push_back(NewSymbol);
    Log(Declaration, "declare " + NewSymbol.DataType + " " + Name, "new symbol " + NewSymbol.SymbolId + " in " + NewSymbol.ScopeId);
    return Symbols.back();
}

// Search from the innermost block outwards; the first match wins (shadowing).
Symbol& SemanticAnalyzer::Lookup(const std::string& Name, const Json& UseNode) {
    for (auto Scope = ScopeStack.rbegin(); Scope != ScopeStack.rend(); ++Scope) {
        auto Found = Scope->second.find(Name);
        if (Found != Scope->second.end()) {
            Symbol& Match = Symbols[Found->second];
            ++Match.Uses;
            return Match;
        }
    }
    throw SemanticError("Variable '" + Name + "' is used before it is declared", LineOf(UseNode), ColumnOf(UseNode));
}

// ---- statements ---------------------------------------------------------------------------
void SemanticAnalyzer::CheckProgram(Json& Program) { CheckBlock(Program["body"]); }

void SemanticAnalyzer::CheckBlock(Json& Block) {
    PushScope(Block["scope_id"].AsString());
    for (Json& Statement : Block["statements"].Items()) CheckStatement(Statement);
    PopScope();
}

void SemanticAnalyzer::CheckStatement(Json& Statement) {
    const std::string Kind = Statement["kind"].AsString();
    if (Kind == "VarDecl") {
        if (Statement.Has("init"))     // checked first: in int x meindalo x; the x is not declared yet
            CheckAssigned(Statement["init"], Statement["name"].AsString(), Statement["datatype"].AsString());
        Statement.Set("symbol_id", Declare(Statement).SymbolId);
    } else if (Kind == "Assign") {
        Symbol& Target = Lookup(Statement["name"].AsString(), Statement);
        std::string Name = Target.Name, DataType = Target.DataType, Id = Target.SymbolId;
        CheckAssigned(Statement["value"], Name, DataType);
        Statement.Set("symbol_id", Id);
    } else if (Kind == "Input") {
        Symbol& Target = Lookup(Statement["name"].AsString(), Statement);
        Statement.Set("symbol_id", Target.SymbolId);
        Log(Statement, "input(" + Target.Name + ")", Target.Name + " is " + Target.SymbolId + ", " + Target.DataType);
    } else if (Kind == "Print") {
        if (Statement["value"]["kind"].AsString() == "StringLiteral")
            Statement["value"].Set("datatype", "string");
        else
            Log(Statement, "print(expression)", "prints a " + CheckExpression(Statement["value"]) + " value");
    } else if (Kind == "If") {
        CheckCondition(Statement["condition"], "agar");
        CheckBlock(Statement["then"]);
        if (!Statement["otherwise"].IsNull()) CheckBlock(Statement["otherwise"]);
    } else if (Kind == "While") {
        CheckCondition(Statement["condition"], "jab tak");
        CheckBlock(Statement["body"]);
    } else if (Kind == "Update") {
        Symbol& Target = Lookup(Statement["name"].AsString(), Statement);
        const std::string& Op = Statement["op"].AsString();
        if (Target.DataType != "int")
            throw SemanticError("'" + Op + "' needs an int variable, but '" + Target.Name + "' is " + Target.DataType,
                                LineOf(Statement), ColumnOf(Statement));
        Statement.Set("symbol_id", Target.SymbolId);
        Log(Statement, Target.Name + Op, Target.Name + " is int: ok");
    } else if (Kind == "Block") {
        CheckBlock(Statement);
    } else {
        throw SemanticError("Unknown statement '" + Kind + "'", LineOf(Statement), ColumnOf(Statement));
    }
}

void SemanticAnalyzer::CheckAssigned(Json& Expression, const std::string& Name, const std::string& DataType) {
    std::string Type = CheckExpression(Expression);
    if (Type != DataType)
        throw SemanticError("Cannot assign a " + Type + " value to '" + Name + "', which is " + DataType,
                            LineOf(Expression), ColumnOf(Expression));
    Log(Expression, Name + " meindalo (" + Type + " value)", Name + " is " + DataType + ": types match");
}

void SemanticAnalyzer::CheckCondition(Json& Expression, const std::string& Keyword) {
    std::string Type = CheckExpression(Expression);
    if (Type != "bool")
        throw SemanticError("The '" + Keyword + "' condition must be bool, not " + Type, LineOf(Expression),
                            ColumnOf(Expression));
    Log(Expression, Keyword + " condition", "bool: ok");
}

// ---- expressions ----------------------------------------------------------------------------
std::string SemanticAnalyzer::CheckExpression(Json& Expression) {
    std::string Type = TypeOf(Expression);
    Expression.Set("datatype", Type);
    return Type;
}

std::string SemanticAnalyzer::TypeOf(Json& Node) {
    const std::string Kind = Node["kind"].AsString();
    if (Kind == "IntLiteral") return "int";
    if (Kind == "BoolLiteral") return "bool";
    if (Kind == "Variable") {
        Symbol& Target = Lookup(Node["name"].AsString(), Node);
        Node.Set("symbol_id", Target.SymbolId);
        Log(Node, "use of " + Target.Name, Target.SymbolId + " (" + Target.DataType + ", declared in " + Target.ScopeId + ")");
        return Target.DataType;
    }
    if (Kind == "Unary") {
        std::string OperandType = CheckExpression(Node["operand"]);
        const std::string& Op = Node["op"].AsString();
        std::string Want = Op == "!" ? "bool" : "int";
        if (OperandType != Want)
            throw SemanticError("Unary '" + Op + "' needs a " + Want + " value, not " + OperandType, LineOf(Node),
                                ColumnOf(Node));
        return Want;
    }
    if (Kind == "Binary") {
        const std::string Op = Node["op"].AsString();
        std::string LeftType = CheckExpression(Node["left"]);
        std::string RightType = CheckExpression(Node["right"]);
        std::string Result;
        if (IsArithmetic(Op) || IsRelational(Op)) {
            if (LeftType != "int" || RightType != "int")
                throw SemanticError("'" + Op + "' needs two int values, not " + LeftType + " and " + RightType, LineOf(Node),
                                    ColumnOf(Node));
            const Json& Right = Node["right"];
            if ((Op == "/" || Op == "%") && Right["kind"].AsString() == "IntLiteral" && Right["value"].AsInt() == 0)
                throw SemanticError("Division by zero", LineOf(Right), ColumnOf(Right));
            Result = IsArithmetic(Op) ? "int" : "bool";
        } else if (IsLogical(Op)) {
            if (LeftType != "bool" || RightType != "bool")
                throw SemanticError("'" + Op + "' needs two bool values, not " + LeftType + " and " + RightType, LineOf(Node),
                                    ColumnOf(Node));
            Result = "bool";
        } else if (IsEquality(Op)) {
            if (LeftType != RightType)
                throw SemanticError("'" + Op + "' cannot compare " + LeftType + " with " + RightType, LineOf(Node),
                                    ColumnOf(Node));
            Result = "bool";
        } else {
            throw SemanticError("Unknown expression '" + Kind + "'", LineOf(Node), ColumnOf(Node));
        }
        Log(Node, LeftType + " " + Op + " " + RightType, Result);
        return Result;
    }
    throw SemanticError("Unknown expression '" + Kind + "'", LineOf(Node), ColumnOf(Node));
}

}  // namespace Citu
