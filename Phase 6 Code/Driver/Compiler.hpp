// =============================================================================
// Phase 6 Code/Driver/Compiler.hpp  -  runs the phases in order and writes the output files
// =============================================================================
//   Phase 2  Lexer              source        -> tokens.json
//   Phase 2  Parser             tokens        -> AST (+ the parse tree for the IDE)
//   Phase 3  SemanticAnalyzer   AST           -> symbols.json, annotated ast.json
//   Phase 4  CodeGenerator      AST           -> ir.json            (-O0, -O1)
//   Phase 5  Optimizer 1 / 2    instructions  -> ir.json            (-O2, -O3)
//   Phase 6  Toolchain          instructions  -> .casm .cobj .cxe .map, output.txt
//
// On an error, diagnostics.json is written instead and the partial output is
// removed, exactly like the original Python driver (citu.py).
// =============================================================================
#pragma once

#include <memory>
#include <string>

#include "../../Phase 4 Code/CodeGenerator.hpp"
#include "../../Phase 1 Code/Shared/CituError.hpp"

namespace Citu {

struct CompileOptions {
    std::string OutputRoot;        // default: <project>/build
    bool TokensOnly = false;
    bool ParseOnly = false;
    bool CheckOnly = false;
    bool Optimize = true;          // false is -O0 (--no-opt)
    int Level = 3;
};

struct CompileOutcome {
    bool Ok = false;
    std::string OutputDirectory;
    std::unique_ptr<CituError> Error;
    bool HasCode = false;
    InstructionList Code;
    Json Report;                   // null at -O0
};

// The folder that holds phase6/ and the default build/ folder.
std::string ProjectHome();

// Python json.dump(data, indent=2, ensure_ascii=False) + "\n".
void WriteJsonFile(const std::string& Path, const Json& Data);

CompileOutcome CompileFile(const std::string& SourcePath, const CompileOptions& Options);

// Python os.path.relpath(path) against the current directory.
std::string RelativePath(const std::string& Path);

}  // namespace Citu
