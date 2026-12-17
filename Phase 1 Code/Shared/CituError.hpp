// =============================================================================
// Phase 1 Code/Shared/CituError.hpp  -  the one error type every phase reports with
// =============================================================================
// A compile error knows which stage found it (lexer, parser, semantic,
// codegen, assembler, linker), the message, and the line and column in the
// source. The driver turns it into diagnostics.json and the IDE shows it on
// the right phase and the right line of the editor.
// =============================================================================
#pragma once

#include <stdexcept>
#include <string>

#include "Json.hpp"

namespace Citu {

class CituError : public std::runtime_error {
public:
    CituError(std::string Stage, std::string Message, int Line, int Column)
        : std::runtime_error(Stage + " error at " + std::to_string(Line) + ":" + std::to_string(Column) + ": " + Message),
          Stage(std::move(Stage)), Message(std::move(Message)), Line(Line), Column(Column) {}

    // {"stage": ..., "message": ..., "line": ..., "column": ...}, the "diagnostic" of diagnostics.json
    Json ToJson() const {
        return Json::Object({{"stage", Stage}, {"message", Message}, {"line", Line}, {"column", Column}});
    }

    std::string Stage;
    std::string Message;
    int Line;
    int Column;
};

// One subclass per stage, so a reader of the code sees at once who raised it.
struct LexerError : CituError {
    LexerError(const std::string& Message, int Line, int Column) : CituError("lexer", Message, Line, Column) {}
};
struct ParseError : CituError {
    ParseError(const std::string& Message, int Line, int Column) : CituError("parser", Message, Line, Column) {}
};
struct SemanticError : CituError {
    SemanticError(const std::string& Message, int Line, int Column) : CituError("semantic", Message, Line, Column) {}
};
struct CodegenError : CituError {
    CodegenError(const std::string& Message, int Line, int Column) : CituError("codegen", Message, Line, Column) {}
};
struct AssemblerError : CituError {
    AssemblerError(const std::string& Message, int Line, int Column = 1) : CituError("assembler", Message, Line, Column) {}
};

// Errors that are not about a source position.
struct LinkError : std::runtime_error { using std::runtime_error::runtime_error; };
struct FormatError : std::runtime_error { using std::runtime_error::runtime_error; };

}  // namespace Citu
