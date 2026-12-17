// =============================================================================
// Phase 2 Code/Lexer.cpp  -  the scanner
// =============================================================================
#include "Lexer.hpp"

#include <limits>

#include "../Phase 1 Code/Language.hpp"
#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

namespace {
bool IsAsciiLetter(char32_t C) { return (C >= U'a' && C <= U'z') || (C >= U'A' && C <= U'Z'); }
bool IsAsciiDigit(char32_t C) { return C >= U'0' && C <= U'9'; }
bool IsWordStart(char32_t C) { return IsAsciiLetter(C) || C == U'_'; }
bool IsWordPart(char32_t C) { return IsAsciiLetter(C) || IsAsciiDigit(C) || C == U'_'; }
}  // namespace

Lexer::Lexer(const std::string& SourceText) : Source(DecodeUtf8(SourceText)) {}

char32_t Lexer::Peek(size_t Offset) const {
    size_t Index = Position + Offset;
    return Index < Source.size() ? Source[Index] : 0;
}

char32_t Lexer::Advance() {
    char32_t Char = Source[Position++];
    if (Char == U'\n') {
        ++Line;
        Column = 1;
    } else {
        ++Column;
    }
    return Char;
}

std::string Lexer::TextFrom(size_t Start) const { return EncodeUtf8(Source.substr(Start, Position - Start)); }

// Spaces, tabs, new lines, // line comments and /* block comments */.
void Lexer::SkipSpaceAndComments() {
    while (!AtEnd()) {
        char32_t Char = Peek();
        if (Char == U' ' || Char == U'\t' || Char == U'\r' || Char == U'\n') {
            Advance();
        } else if (Char == U'/' && Peek(1) == U'/') {
            while (!AtEnd() && Peek() != U'\n') Advance();
        } else if (Char == U'/' && Peek(1) == U'*') {
            int CommentLine = Line, CommentColumn = Column;
            Advance();
            Advance();
            while (true) {
                if (AtEnd()) throw LexerError("Unfinished block comment", CommentLine, CommentColumn);
                if (Peek() == U'*' && Peek(1) == U'/') {
                    Advance();
                    Advance();
                    break;
                }
                Advance();
            }
        } else {
            break;
        }
    }
}

// A keyword (agar, meindalo, ...) or a variable name.
Token Lexer::ReadWord(int StartLine, int StartColumn) {
    while (!AtEnd() && IsWordPart(Peek())) Advance();
    std::string Word = TextFrom(TokenStart);
    std::string Kind = LookupKeyword(Word);
    if (Kind.empty()) Kind = "IDENT";
    Json Value;
    if (Kind == "TRUE") Value = Json(true);
    if (Kind == "FALSE") Value = Json(false);
    return Token{Kind, Word, StartLine, StartColumn, Value};
}

// Digits; a letter straight after them is an error (12abc).
Token Lexer::ReadNumber(int StartLine, int StartColumn) {
    while (!AtEnd() && IsAsciiDigit(Peek())) Advance();
    if (!AtEnd() && IsWordStart(Peek())) throw LexerError("Invalid number: digits followed by letters", StartLine, StartColumn);
    std::string Digits = TextFrom(TokenStart);
    int64_t Value = 0;
    for (char Digit : Digits) {
        if (!CheckedMultiply(Value, 10, Value) || !CheckedAdd(Value, Digit - '0', Value))
            throw LexerError("Number is too large (Citu ints are 32-bit)", StartLine, StartColumn);
    }
    return Token{"INT_LIT", Digits, StartLine, StartColumn, Json(static_cast<long long>(Value))};
}

// "text" with the escapes \n \t \" \\ ; a string may not cross a line.
Token Lexer::ReadString(int StartLine, int StartColumn) {
    Advance();                                       // the opening quote
    std::u32string Text;
    while (true) {
        if (AtEnd() || Peek() == U'\n') throw LexerError("Unterminated string literal", StartLine, StartColumn);
        char32_t Char = Advance();
        if (Char == U'"') break;
        if (Char != U'\\') {
            Text += Char;
            continue;
        }
        if (AtEnd()) throw LexerError("Unterminated string literal", StartLine, StartColumn);
        char32_t Escape = Advance();
        bool Known = false;
        for (const auto& Entry : EscapeTable) {
            if (Entry.first == Escape) {
                Text += Entry.second;
                Known = true;
            }
        }
        if (!Known) throw LexerError("Unknown escape sequence \\" + EncodeUtf8(Escape), Line, Column - 2);
    }
    return Token{"STRING_LIT", TextFrom(TokenStart), StartLine, StartColumn, Json(EncodeUtf8(Text))};
}

TokenList Lexer::Tokenize() {
    TokenList Tokens;
    while (true) {
        SkipSpaceAndComments();
        if (AtEnd()) {
            Tokens.push_back(Token{"EOF", "", Line, Column, Json()});
            return Tokens;
        }
        int StartLine = Line, StartColumn = Column;
        TokenStart = Position;
        char32_t Char = Peek();
        std::string Pair = EncodeUtf8(Char) + (Peek(1) ? EncodeUtf8(Peek(1)) : "");
        std::string Single = EncodeUtf8(Char);

        if (IsWordStart(Char)) {
            Tokens.push_back(ReadWord(StartLine, StartColumn));
        } else if (IsAsciiDigit(Char)) {
            Tokens.push_back(ReadNumber(StartLine, StartColumn));
        } else if (Char == U'"') {
            Tokens.push_back(ReadString(StartLine, StartColumn));
        } else if (!LookupTwoCharOperator(Pair).empty()) {
            Advance();
            Advance();
            Tokens.push_back(Token{LookupTwoCharOperator(Pair), Pair, StartLine, StartColumn, Json()});
        } else if (Char == U'=') {                      // "==" was matched above
            throw LexerError("'=' is not allowed in Citu: assign with 'meindalo' (x meindalo 5;) and compare with '=='",
                             StartLine, StartColumn);
        } else if (Char == U'&' || Char == U'|') {
            throw LexerError("Unexpected character '" + Single + "' (did you mean '" + Single + Single + "'?)", StartLine,
                             StartColumn);
        } else if (!LookupOneCharOperator(Single).empty()) {
            Advance();
            Tokens.push_back(Token{LookupOneCharOperator(Single), Single, StartLine, StartColumn, Json()});
        } else {
            throw LexerError("Unknown symbol '" + Single + "'", StartLine, StartColumn);
        }
    }
}

TokenList Tokenize(const std::string& SourceText) { return Lexer(SourceText).Tokenize(); }

}  // namespace Citu
