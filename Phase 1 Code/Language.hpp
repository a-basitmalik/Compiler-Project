// =============================================================================
// Phase 1 Code/Language.hpp  -  the Citu language definition (Phase 1)
// =============================================================================
// Phase 1 of the project is the design of the language itself. In the C++
// compiler that design lives here, as data, and the later phases read it:
//
//   * the lexer (Phase 2) uses the keyword, operator and escape tables
//   * the parser (Phase 2) uses the precedence levels and type keywords
//   * the IDE shows the grammar rules and marks the ones a program used
//
// The same grammar is written out in EBNF in Phase1/Grammar.ebnf.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Citu {

// Keyword spelling -> token kind. "meindalo" is the assignment keyword.
extern const std::vector<std::pair<std::string, std::string>> KeywordTable;

// Two-character operators are tried before one-character ones, so the
// longest operator always wins ("<=" is never read as "<" then "=").
extern const std::vector<std::pair<std::string, std::string>> TwoCharOperatorTable;
extern const std::vector<std::pair<std::string, std::string>> OneCharOperatorTable;

// Escape letter -> the character it stands for inside "text": \n \t \" \\.
extern const std::vector<std::pair<char32_t, char32_t>> EscapeTable;

// The binary operator levels, loosest first: OR, AND, EQ, REL, ADD, MUL.
// Each level maps a token kind to the operator text stored in the AST.
struct BinaryLevel {
    std::string Name;
    std::vector<std::pair<std::string, std::string>> Operators;   // token kind -> operator
};
extern const std::vector<BinaryLevel> BinaryLevels;

// "INT" -> "int", "BOOL" -> "bool": the two types.
extern const std::vector<std::pair<std::string, std::string>> TypeKeywordTable;

// How a token kind is described in error messages: "LPAREN" -> "'('".
extern const std::vector<std::pair<std::string, std::string>> TokenDescriptionTable;

// The grammar rules, for the IDE and the report: name, EBNF text, plain meaning.
struct GrammarRule {
    std::string Name;
    std::string Ebnf;
    std::string Meaning;
};
extern const std::vector<GrammarRule> GrammarRules;

// Small lookups over the tables above ("" when there is no entry).
std::string LookupKeyword(const std::string& Word);
std::string LookupTwoCharOperator(const std::string& Text);
std::string LookupOneCharOperator(const std::string& Text);
std::string LookupTypeKeyword(const std::string& Kind);
std::string DescribeTokenKind(const std::string& Kind);

}  // namespace Citu
