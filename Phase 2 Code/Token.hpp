// =============================================================================
// Phase 2 Code/Token.hpp  -  one token produced by the lexer
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

// A token: its kind (IDENT, INT_LIT, AGAR, ...), the exact source text, where
// it starts, and its value for literals (an int for INT_LIT, the decoded text
// for STRING_LIT, true / false for TRUE / FALSE, otherwise null).
struct Token {
    std::string Kind;
    std::string Lexeme;
    int Line = 1;
    int Column = 1;
    Json Value;

    // {"kind", "lexeme", "line", "column", "value"}: one entry of tokens.json
    Json ToJson() const {
        return Json::Object({{"kind", Kind}, {"lexeme", Lexeme}, {"line", Line}, {"column", Column}, {"value", Value}});
    }
};

using TokenList = std::vector<Token>;

}  // namespace Citu
