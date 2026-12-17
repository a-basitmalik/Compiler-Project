// =============================================================================
// Phase 3 Code/SemanticAnalyzer.hpp  -  scopes, the symbol table and type checking
// =============================================================================
// Walks the AST from the parser and checks the rules the grammar cannot:
//
//   * a variable is declared before it is used, and only once per block
//   * a name declared in an inner block may hide one from an outer block
//   * agar / jab tak conditions must be bool
//   * ++ and -- work only on int variables
//   * x meindalo value and int x meindalo value need a value of the variable's type
//   * + - * / % < <= > >= need int operands; && || ! need bool operands;
//     == and != need two values of the same type
//   * dividing by the constant 0 is an error
//
// While checking it builds the symbol table (one Symbol per declaration, each
// with its own ID SY001, SY002, ...) and annotates the AST in place: every
// expression gets "datatype" and every variable use gets the "symbol_id" it
// refers to. It also keeps a CheckLog, one line per decision it made, which
// the IDE shows as the "what the semantic analyzer did" list.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

struct Symbol {
    std::string SymbolId;     // SY001
    std::string Name;         // the name in the source
    std::string DataType;     // int or bool
    std::string ScopeId;      // SC001: the block that declared it
    int Line = 0;
    int Column = 0;
    int Uses = 0;             // how many times the program reads or writes it

    Json ToJson() const;      // one entry of symbols.json
};

class SemanticAnalyzer {
public:
    // Checks Program and annotates it in place. Throws SemanticError.
    void CheckProgram(Json& Program);

    std::vector<Symbol> Symbols;       // the symbol table, in declaration order
    Json Scopes = Json::MakeArray();   // every scope with its parent and depth
    Json CheckLog = Json::MakeArray(); // {"line", "column", "check", "result"} for the IDE

private:
    // ---- scopes
    void PushScope(const std::string& ScopeId);
    void PopScope();
    Symbol& Declare(const Json& Declaration);
    Symbol& Lookup(const std::string& Name, const Json& UseNode);

    // ---- statements
    void CheckBlock(Json& Block);
    void CheckStatement(Json& Statement);
    void CheckAssigned(Json& Expression, const std::string& Name, const std::string& DataType);
    void CheckCondition(Json& Expression, const std::string& Keyword);

    // ---- expressions: sets node["datatype"] and returns it
    std::string CheckExpression(Json& Expression);
    std::string TypeOf(Json& Expression);

    void Log(const Json& Node, const std::string& Check, const std::string& Result);

    // (scope id, name -> index into Symbols), innermost scope last
    std::vector<std::pair<std::string, std::map<std::string, size_t>>> ScopeStack;
};

}  // namespace Citu
