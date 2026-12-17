// =============================================================================
// Phase 2 Code/Parser.hpp  -  tokens into an abstract syntax tree (AST)
// =============================================================================
// A recursive-descent, LL(1) parser: one method per grammar rule, and every
// decision is made by looking at the current token only (Statement looks at
// the token after an identifier's name: meindalo, ++ or --, which is the
// left-factored form  Identifier ( "meindalo" Expression | "++" | "--" ) ";").
//
// Expressions are parsed from the loosest level (||) to the tightest (unary
// ! and -). Each level is a loop, which is how EBNF repetition removes the
// left recursion of  AddExpr = AddExpr "+" MulExpr  and keeps operators
// left-associative: 10 - 4 - 3 is (10 - 4) - 3.
//
// The AST is made of Json objects, exactly like the Python version's
// dictionaries, so it can be written straight to ast.json. Every node has a
// kind, line and column; every Block gets a scope ID (SC001, SC002, ...).
// =============================================================================
#pragma once

#include "../Phase 1 Code/Shared/Json.hpp"
#include "ParseTree.hpp"
#include "Token.hpp"

namespace Citu {

class Parser {
public:
    // TreeRecorder may be null; when given, the concrete parse tree is recorded too.
    explicit Parser(const TokenList& Tokens, ParseTreeBuilder* TreeRecorder = nullptr);
    Json ParseProgram();

private:
    // ---- token helpers
    const Token& Current() const { return Tokens[Index]; }
    const Token& NextToken() const { return Tokens[Index + 1 < Tokens.size() ? Index + 1 : Index]; }
    bool At(const std::string& Kind) const { return Current().Kind == Kind; }
    Token Take();                                                 // consume the current token
    Token Expect(const std::string& Kind, const std::string& Context = "");
    std::string NewScopeId();
    std::string FoundText() const;                                // "end of file" or 'lexeme'

    // ---- statements (one method per grammar rule)
    Json ParseBlock();
    Json ParseStatement();
    Json ParseVarDecl();
    Json ParseInput();
    Json ParsePrint();
    Json ParseIf();
    Json ParseWhile();
    Json ParseAssignOrUpdate();

    // ---- expressions
    Json ParseExpression();
    Json ParseLevel(size_t Level);
    Json ParseUnary();
    Json ParsePrimary();

    const TokenList& Tokens;
    size_t Index = 0;
    int ScopeCount = 0;
    ParseTreeBuilder* TreeRecorder;
};

// A new AST node {"kind", "line", "column"} at the token's position.
Json MakeNode(const std::string& Kind, const Token& At);

// Convenience: Parser(Tokens).ParseProgram()
Json Parse(const TokenList& Tokens, ParseTreeBuilder* TreeRecorder = nullptr);

}  // namespace Citu
