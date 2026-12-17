// =============================================================================
// Phase 6 Code/Driver/Compiler.cpp
// =============================================================================
#include "Compiler.hpp"

#include <filesystem>

#include "../../Phase 2 Code/Lexer.hpp"
#include "../../Phase 2 Code/Parser.hpp"
#include "../../Phase 3 Code/SemanticAnalyzer.hpp"
#include "../../Phase 5 Code/Pipeline.hpp"
#include "../../Phase 1 Code/Shared/TextUtils.hpp"

#ifndef CITU_HOME
#define CITU_HOME "."
#endif

namespace Citu {

static const std::vector<std::string> OutputFiles = {"tokens.json", "ast.json", "symbols.json", "ir.json"};

std::string ProjectHome() {
    if (const char* FromEnvironment = std::getenv("CITU_HOME")) return FromEnvironment;
    return CITU_HOME;
}

void WriteJsonFile(const std::string& Path, const Json& Data) { WriteFile(Path, Data.Dump(2) + "\n"); }

std::string RelativePath(const std::string& Path) {
    namespace fs = std::filesystem;
    fs::path Absolute = fs::absolute(fs::path(Path)).lexically_normal();
    fs::path Here = fs::current_path().lexically_normal();
    std::string Out = Absolute.lexically_relative(Here).string();
    if (!Out.empty() && Out.back() == '/') Out.pop_back();
    return Out.empty() ? "." : Out;
}

CompileOutcome CompileFile(const std::string& SourcePath, const CompileOptions& Options) {
    CompileOutcome Outcome;
    std::string Name = StemName(SourcePath);
    std::string Root = Options.OutputRoot.empty() ? JoinPath(ProjectHome(), "build") : Options.OutputRoot;
    Outcome.OutputDirectory = JoinPath(Root, Name);
    MakeDirectories(Outcome.OutputDirectory);
    for (const std::string& Old : OutputFiles) RemoveFile(JoinPath(Outcome.OutputDirectory, Old));
    RemoveFile(JoinPath(Outcome.OutputDirectory, "diagnostics.json"));

    std::string Source = ReadFile(SourcePath);
    std::string BaseName = Citu::BaseName(SourcePath);
    try {
        TokenList Tokens = Tokenize(Source);
        Json TokenArray = Json::MakeArray();
        for (const Token& Item : Tokens) TokenArray.Push(Item.ToJson());
        WriteJsonFile(JoinPath(Outcome.OutputDirectory, "tokens.json"),
                      Json::Object({{"format", "citu-tokens-v1"}, {"source", BaseName}, {"tokens", TokenArray}}));
        if (!Options.TokensOnly) {
            Json Ast = Parse(Tokens);
            if (!Options.ParseOnly) {
                SemanticAnalyzer Analyzer;
                Analyzer.CheckProgram(Ast);
                Json SymbolArray = Json::MakeArray();
                for (const Symbol& Entry : Analyzer.Symbols) SymbolArray.Push(Entry.ToJson());
                WriteJsonFile(JoinPath(Outcome.OutputDirectory, "symbols.json"),
                              Json::Object({{"format", "citu-symbols-v1"},
                                            {"source", BaseName},
                                            {"scopes", Analyzer.Scopes},
                                            {"symbols", SymbolArray}}));
                if (!Options.CheckOnly) {
                    int Level = Options.Optimize ? Options.Level : 0;
                    IrResult Ir = CompileIr(Ast, Analyzer.Symbols, Level);
                    Json Variables = Json::MakeArray();
                    for (const Symbol& Entry : Analyzer.Symbols)
                        Variables.Push(Json::Object({{"symbol_id", Entry.SymbolId}, {"name", Entry.Name}, {"datatype", Entry.DataType}}));
                    Json Instructions = Json::MakeArray();
                    for (const Json& Instruction : Ir.Code) Instructions.Push(Instruction);
                    Json IrFile = Json::Object({{"format", Level == 3 ? "citu-vm-v2" : "citu-vm-v1"},
                                                {"source", BaseName},
                                                {"optimized", Level > 0},
                                                {"opt_level", Level},
                                                {"max_stack", Ir.MaxStack},
                                                {"variables", Variables},
                                                {"instructions", Instructions}});
                    if (!Ir.Report.IsNull()) IrFile.Set("optimization", Ir.Report);
                    WriteJsonFile(JoinPath(Outcome.OutputDirectory, "ir.json"), IrFile);
                    Outcome.HasCode = true;
                    Outcome.Code = Ir.Code;
                    Outcome.Report = Ir.Report;
                }
            }
            WriteJsonFile(JoinPath(Outcome.OutputDirectory, "ast.json"),
                          Json::Object({{"format", "citu-ast-v1"}, {"source", BaseName}, {"root", Ast}}));
        }
    } catch (const CituError& Error) {
        WriteJsonFile(JoinPath(Outcome.OutputDirectory, "diagnostics.json"),
                      Json::Object({{"status", "error"}, {"source", BaseName}, {"diagnostic", Error.ToJson()}}));
        // Remove partial output so the folder only holds the diagnostics.
        for (const std::string& Old : OutputFiles) RemoveFile(JoinPath(Outcome.OutputDirectory, Old));
        Outcome.Error = std::make_unique<CituError>(Error);
        Outcome.HasCode = false;
        Outcome.Code.clear();
        Outcome.Report = Json();
        return Outcome;
    }
    Outcome.Ok = true;
    return Outcome;
}

}  // namespace Citu
