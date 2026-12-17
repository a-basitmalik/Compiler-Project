// =============================================================================
// Phase 2 Code/Parser.cpp  -  recursive descent, one method per grammar rule
// =============================================================================
#include "Parser.hpp"

#include <cstdio>

#include "../Phase 1 Code/Language.hpp"
#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

using RuleScope = ParseTreeBuilder::RuleScope;

namespace {
// The parse-tree rule name of each binary level: OR -> OrExpr, MUL -> MulExpr.
std::string LevelRuleName(const std::string& LevelName) {
    if (LevelName == "OR") return "OrExpr";
    if (LevelName == "AND") return "AndExpr";
    if (LevelName == "EQ") return "EqExpr";
    if (LevelName == "REL") return "RelExpr";
    if (LevelName == "ADD") return "AddExpr";
    return "MulExpr";
}
}  // namespace

Json MakeNode(const std::string& Kind, const Token& At) {
    return Json::Object({{"kind", Kind}, {"line", At.Line}, {"column", At.Column}});
}

Parser::Parser(const TokenList& Tokens, ParseTreeBuilder* TreeRecorder) : Tokens(Tokens), TreeRecorder(TreeRecorder) {}

// ---- token helpers ---------------------------------------------------------------
Token Parser::Take() {
    Token Consumed = Current();
    if (Consumed.Kind != "EOF") ++Index;
    if (TreeRecorder) TreeRecorder->AddToken(Consumed);
    return Consumed;
}

std::string Parser::FoundText() const { return Current().Kind == "EOF" ? "end of file" : PyRepr(Current().Lexeme); }

Token Parser::Expect(const std::string& Kind, const std::string& Context) {
    if (Current().Kind != Kind) {
        std::string Where = Context.empty() ? "" : " " + Context;
        throw ParseError("Expected " + DescribeTokenKind(Kind) + Where + " but found " + FoundText(), Current().Line,
                         Current().Column);
    }
    return Take();
}

std::string Parser::NewScopeId() {
    char Buffer[16];
    std::snprintf(Buffer, sizeof Buffer, "SC%03d", ++ScopeCount);
    return Buffer;
}

// ---- Program = "main" "(" ")" Block EOF ------------------------------------------
Json Parser::ParseProgram() {
    RuleScope Rule(TreeRecorder, "Program");
    Token Start = Expect("MAIN", "at the start of the program");
    Expect("LPAREN", "after 'main'");
    Expect("RPAREN", "after 'main('");
    Json Body = ParseBlock();
    if (!At("EOF"))
        throw ParseError("Unexpected " + PyRepr(Current().Lexeme) + " after the end of main()", Current().Line,
                         Current().Column);
    if (TreeRecorder) TreeRecorder->AddToken(Current());       // the EOF token ends the derivation
    Json Program = MakeNode("Program", Start);
    Program.Set("body", Body);
    return Program;
}

// ---- Block = "{" { Statement } "}" ---------------------------------------------------
Json Parser::ParseBlock() {
    RuleScope Rule(TreeRecorder, "Block");
    Token Open = Expect("LBRACE", "to start a block");
    std::string ScopeId = NewScopeId();
    Json Statements = Json::MakeArray();
    while (!At("RBRACE")) {
        if (At("EOF")) throw ParseError("Missing '}' to close the block", Open.Line, Open.Column);
        Statements.Push(ParseStatement());
    }
    Take();
    Json Block = MakeNode("Block", Open);
    Block.Set("scope_id", ScopeId);
    Block.Set("statements", Statements);
    return Block;
}

// ---- Statement: the current token decides which rule follows ---------------------------
Json Parser::ParseStatement() {
    RuleScope Rule(TreeRecorder, "Statement");
    const std::string& Kind = Current().Kind;
    if (!LookupTypeKeyword(Kind).empty()) return ParseVarDecl();
    if (Kind == "INPUT") return ParseInput();
    if (Kind == "PRINT") return ParsePrint();
    if (Kind == "AGAR") return ParseIf();
    if (Kind == "JAB") return ParseWhile();
    if (Kind == "IDENT") return ParseAssignOrUpdate();
    if (Kind == "LBRACE") return ParseBlock();
    if (Kind == "MAGAR") throw ParseError("'magar' without a matching 'agar'", Current().Line, Current().Column);
    throw ParseError("Expected a statement but found " + FoundText(), Current().Line, Current().Column);
}

// ---- VarDecl = Type Identifier [ "meindalo" Expression ] ";" ------------------------------
Json Parser::ParseVarDecl() {
    RuleScope Rule(TreeRecorder, "VarDecl");
    Token TypeToken;
    {
        RuleScope TypeRule(TreeRecorder, "Type");
        TypeToken = Take();
    }
    Token Name = Expect("IDENT", "after '" + TypeToken.Lexeme + "'");
    Json Declaration = MakeNode("VarDecl", TypeToken);
    Declaration.Set("datatype", LookupTypeKeyword(TypeToken.Kind));
    Declaration.Set("name", Name.Lexeme);
    if (At("ASSIGN")) {                                // int x meindalo expression;
        Take();
        Declaration.Set("init", ParseExpression());
    }
    Expect("SEMI", "after the declaration");
    return Declaration;
}

// ---- InputStmt = "input" "(" Identifier ")" ";" ---------------------------------------------
Json Parser::ParseInput() {
    RuleScope Rule(TreeRecorder, "InputStmt");
    Token Keyword = Take();
    Expect("LPAREN", "after 'input'");
    Token Name = Expect("IDENT", "inside input()");
    Expect("RPAREN", "after the variable name");
    Expect("SEMI", "after input(...)");
    Json Input = MakeNode("Input", Keyword);
    Input.Set("name", Name.Lexeme);
    return Input;
}

// ---- PrintStmt = "print" "(" ( StringLiteral | Expression ) ")" ";" -----------------------------
Json Parser::ParsePrint() {
    RuleScope Rule(TreeRecorder, "PrintStmt");
    Token Keyword = Take();
    Expect("LPAREN", "after 'print'");
    Json Value;
    if (At("STRING_LIT")) {
        Token Text = Take();
        Value = MakeNode("StringLiteral", Text);
        Value.Set("value", Text.Value);
    } else {
        Value = ParseExpression();
    }
    Expect("RPAREN", "to close print(...)");
    Expect("SEMI", "after print(...)");
    Json Print = MakeNode("Print", Keyword);
    Print.Set("value", Value);
    return Print;
}

// ---- IfStmt = "agar" "(" Expression ")" Block [ "magar" Block ] --------------------------------
Json Parser::ParseIf() {
    RuleScope Rule(TreeRecorder, "IfStmt");
    Token Keyword = Take();
    Expect("LPAREN", "after 'agar'");
    Json Condition = ParseExpression();
    Expect("RPAREN", "after the condition");
    Json ThenBlock = ParseBlock();
    Json ElseBlock;
    if (At("MAGAR")) {
        Take();
        ElseBlock = ParseBlock();
    }
    Json If = MakeNode("If", Keyword);
    If.Set("condition", Condition);
    If.Set("then", ThenBlock);
    If.Set("otherwise", ElseBlock);
    return If;
}

// ---- WhileStmt = "jab" "tak" "(" Expression ")" Block --------------------------------------------
Json Parser::ParseWhile() {
    RuleScope Rule(TreeRecorder, "WhileStmt");
    Token Keyword = Take();
    Expect("TAK", "after 'jab' (the loop is 'jab tak')");
    Expect("LPAREN", "after 'jab tak'");
    Json Condition = ParseExpression();
    Expect("RPAREN", "after the condition");
    Json Body = ParseBlock();
    Json While = MakeNode("While", Keyword);
    While.Set("condition", Condition);
    While.Set("body", Body);
    return While;
}

// ---- AssignStmt = Identifier "meindalo" Expression ";"   |   UpdateStmt = Identifier ("++" | "--") ";"
Json Parser::ParseAssignOrUpdate() {
    RuleScope Rule(TreeRecorder, NextToken().Kind == "ASSIGN" ? "AssignStmt" : "UpdateStmt");
    Token Name = Take();
    if (At("ASSIGN")) {                                 // x meindalo expression;
        Take();
        Json Value = ParseExpression();
        Expect("SEMI", "after the assignment");
        Json Assign = MakeNode("Assign", Name);
        Assign.Set("name", Name.Lexeme);
        Assign.Set("value", Value);
        return Assign;
    }
    if (!At("INC") && !At("DEC"))
        throw ParseError("Expected 'meindalo', '++' or '--' after " + PyRepr(Name.Lexeme), Current().Line, Current().Column);
    Token Operator = Take();
    Expect("SEMI", "after '" + Operator.Lexeme + "'");
    Json Update = MakeNode("Update", Name);
    Update.Set("name", Name.Lexeme);
    Update.Set("op", Operator.Lexeme);
    return Update;
}

// ---- expressions -------------------------------------------------------------------------------
Json Parser::ParseExpression() {
    RuleScope Rule(TreeRecorder, "Expression");
    return ParseLevel(0);
}

// One binary level: Operand { Operator Operand }, building a left-leaning tree.
Json Parser::ParseLevel(size_t Level) {
    if (Level == BinaryLevels.size()) return ParseUnary();
    RuleScope Rule(TreeRecorder, LevelRuleName(BinaryLevels[Level].Name));
    const auto& Operators = BinaryLevels[Level].Operators;
    Json Left = ParseLevel(Level + 1);
    while (true) {
        std::string OperatorText;
        for (const auto& Entry : Operators)
            if (Entry.first == Current().Kind) OperatorText = Entry.second;
        if (OperatorText.empty()) break;
        Token Operator = Take();
        Json Right = ParseLevel(Level + 1);
        Json Binary = MakeNode("Binary", Operator);
        Binary.Set("op", OperatorText);
        Binary.Set("left", Left);
        Binary.Set("right", Right);
        Left = Binary;
    }
    return Left;
}

// UnaryExpr = ( "!" | "-" ) UnaryExpr | Primary
Json Parser::ParseUnary() {
    RuleScope Rule(TreeRecorder, "UnaryExpr");
    if (At("NOT") || At("MINUS")) {
        Token Operator = Take();
        Json Operand = ParseUnary();
        Json Unary = MakeNode("Unary", Operator);
        Unary.Set("op", Operator.Lexeme);
        Unary.Set("operand", Operand);
        return Unary;
    }
    return ParsePrimary();
}

// Primary = Integer | "true" | "false" | Identifier | "(" Expression ")"
Json Parser::ParsePrimary() {
    RuleScope Rule(TreeRecorder, "Primary");
    Token Here = Current();
    if (Here.Kind == "INT_LIT" || Here.Kind == "TRUE" || Here.Kind == "FALSE") {
        Take();
        Json Literal = MakeNode(Here.Kind == "INT_LIT" ? "IntLiteral" : "BoolLiteral", Here);
        Literal.Set("value", Here.Value);
        return Literal;
    }
    if (Here.Kind == "IDENT") {
        Take();
        Json Variable = MakeNode("Variable", Here);
        Variable.Set("name", Here.Lexeme);
        return Variable;
    }
    if (Here.Kind == "LPAREN") {
        Take();
        Json Inner = ParseExpression();
        Expect("RPAREN", "to close the bracket");
        return Inner;
    }
    if (Here.Kind == "STRING_LIT")
        throw ParseError("Text can only be printed on its own, not used in an expression", Here.Line, Here.Column);
    throw ParseError("Expected an expression but found " + FoundText(), Here.Line, Here.Column);
}

Json Parse(const TokenList& Tokens, ParseTreeBuilder* TreeRecorder) { return Parser(Tokens, TreeRecorder).ParseProgram(); }

}  // namespace Citu
