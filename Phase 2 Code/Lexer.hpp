// =============================================================================
// Phase 2 Code/Lexer.hpp  -  characters into tokens
// =============================================================================
// The lexer reads the source one character at a time and produces the token
// list. Spaces and comments are skipped, the longest operator always wins,
// and an EOF token is added at the end. It stops with a LexerError on:
//   an unknown symbol, a lone '=' (assignment is the word meindalo), a single
//   '&' or '|', an unknown escape, an unterminated string or block comment,
//   and digits followed by letters (12abc).
// =============================================================================
#pragma once

#include <string>

#include "Token.hpp"

namespace Citu {

class Lexer {
public:
    explicit Lexer(const std::string& SourceText);
    TokenList Tokenize();

private:
    char32_t Peek(size_t Offset = 0) const;    // 0 at the end of the source
    char32_t Advance();                        // take one character, keeping line and column
    bool AtEnd() const { return Position >= Source.size(); }
    void SkipSpaceAndComments();
    Token ReadWord(int StartLine, int StartColumn);
    Token ReadNumber(int StartLine, int StartColumn);
    Token ReadString(int StartLine, int StartColumn);
    std::string TextFrom(size_t Start) const;  // the source text from Start to the current position

    std::u32string Source;
    size_t Position = 0;
    size_t TokenStart = 0;
    int Line = 1;
    int Column = 1;
};

// Convenience: Lexer(SourceText).Tokenize()
TokenList Tokenize(const std::string& SourceText);

}  // namespace Citu
