// =============================================================================
// Presentation/ArtifactCollector.cpp
// =============================================================================
#include "ArtifactCollector.hpp"

#include <chrono>
#include <filesystem>
#include <functional>

#include "../Phase 6 Code/Driver/Compiler.hpp"
#include "../Phase 2 Code/Lexer.hpp"
#include "../Phase 2 Code/Parser.hpp"
#include "../Phase 3 Code/SemanticAnalyzer.hpp"
#include "../Phase 4 Code/AstOptimizer.hpp"
#include "../Phase 4 Code/OptimizingGenerator.hpp"
#include "../Phase 4 Code/Verifier.hpp"
#include "../Phase 5 Code/ConstantPropagation.hpp"
#include "../Phase 5 Code/ControlFlowGraph.hpp"
#include "../Phase 5 Code/DeadCodeElimination.hpp"
#include "../Phase 5 Code/Pipeline.hpp"
#include "../Phase 6 Code/Cvm.hpp"
#include "../Phase 6 Code/ObjDump.hpp"
#include "../Phase 6 Code/Toolchain.hpp"
#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace fs = std::filesystem;

namespace Citu {

std::string ValidUtf8(const std::string& Text) {
    std::string Out;
    size_t Index = 0;
    while (Index < Text.size()) {
        unsigned char Lead = static_cast<unsigned char>(Text[Index]);
        size_t Length = Lead < 0x80 ? 1 : (Lead >> 5) == 0x6 ? 2 : (Lead >> 4) == 0xE ? 3 : (Lead >> 3) == 0x1E ? 4 : 0;
        bool Good = Length > 0 && Index + Length <= Text.size();
        for (size_t Next = 1; Good && Next < Length; ++Next)
            Good = (static_cast<unsigned char>(Text[Index + Next]) & 0xC0) == 0x80;
        if (Good) {
            Out.append(Text, Index, Length);
            Index += Length;
        } else {
            Out += "\xEF\xBF\xBD";                                   // U+FFFD
            Index++;
        }
    }
    return Out;
}

// "00000000  43 49 54 55 4f 42 4a 00  01 00 ...  |CITUOBJ.........|"
static std::string HexDump(const Bytes& Data, size_t Limit = 65536) {
    std::vector<std::string> Lines;
    for (size_t Row = 0; Row < Data.size() && Row < Limit; Row += 16) {
        std::string Hexes, Characters;
        for (size_t Column = 0; Column < 16; ++Column) {
            if (Row + Column < Data.size()) {
                uint8_t Byte = Data[Row + Column];
                Hexes += Hex(Byte, 2) + " ";
                Characters += (Byte >= 32 && Byte < 127) ? static_cast<char>(Byte) : '.';
            } else {
                Hexes += "   ";
            }
            if (Column == 7) Hexes += " ";
        }
        Lines.push_back(Hex(Row, 8) + "  " + Hexes + " |" + Characters + "|");
    }
    if (Data.size() > Limit) Lines.push_back("... (" + std::to_string(Data.size() - Limit) + " more bytes)");
    return Join(Lines, "\n");
}

static Json CodeToJson(const InstructionList& Code) {
    Json Out = Json::MakeArray();
    for (const Json& Instruction : Code) Out.Push(Instruction);
    return Out;
}

static Json ObjectDetails(const ObjectFile& Object) {
    Json Symbols = Json::MakeArray(), Relocations = Json::MakeArray();
    for (const ObjectSymbol& Symbol : Object.Symbols)
        Symbols.Push(Json::Object({{"name", Symbol.Name}, {"section", SectionName(Symbol.Section)},
                                   {"value", static_cast<int64_t>(Symbol.Value)},
                                   {"binding", Symbol.Bind == BindingGlobal ? "GLOBAL" : "local"}}));
    for (const Relocation& Fix : Object.Relocations)
        Relocations.Push(Json::Object({{"section", SectionName(Fix.Section)}, {"offset", static_cast<int64_t>(Fix.Offset)},
                                       {"symbol", Object.Symbols.at(Fix.Symbol).Name}, {"addend", static_cast<int64_t>(Fix.Addend)}}));
    return Json::Object({{"text_size", static_cast<int64_t>(Object.Text.size())},
                         {"rodata_size", static_cast<int64_t>(Object.Rodata.size())},
                         {"bss_size", static_cast<int64_t>(Object.BssSize)},
                         {"symbols", Symbols},
                         {"relocations", Relocations}});
}

static Json FileEntry(const std::string& Path, const std::string& Shown) {
    std::string Data = ReadFile(Path);
    bool IsText = EndsWith(Path, ".json") || EndsWith(Path, ".casm") || EndsWith(Path, ".map") || EndsWith(Path, ".txt") ||
                  EndsWith(Path, ".citu");
    std::string Kind = EndsWith(Path, ".json") ? "json" : IsText ? "text" : "binary";
    std::string Content = IsText ? ValidUtf8(Data.size() > 400000 ? Data.substr(0, 400000) + "\n..." : Data) : HexDump(ToBytes(Data));
    std::string Dump;
    if (!IsText) {
        try {
            Dump = Join(DumpBinary(ToBytes(Data), BaseName(Path)), "\n");
        } catch (const std::exception&) {
        }
    }
    return Json::Object({{"path", Shown}, {"size", static_cast<int64_t>(Data.size())}, {"kind", Kind},
                         {"content", Content}, {"dump", ValidUtf8(Dump)}});
}

Json CollectArtifacts(const RunRequest& Request) {
    using Clock = std::chrono::steady_clock;
    std::string Name = StemName(Request.FileName);
    std::string OutputDirectory = JoinPath(Request.BuildRoot, Name);
    MakeDirectories(OutputDirectory);
    for (const auto& Entry : fs::directory_iterator(OutputDirectory))
        if (Entry.is_regular_file()) RemoveFile(Entry.path().string());

    Json Result = Json::Object({{"file", Request.FileName}, {"level", Request.Level}, {"ok", false}, {"error", Json()},
                                {"reached", Json::MakeArray()}, {"timings", Json::MakeObject()}});
    std::string Phase = "phase2";
    auto Timed = [&](const std::string& Key, const std::function<void()>& Work) {
        auto Start = Clock::now();
        Work();
        double Milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - Start).count();
        Result["timings"].Set(Key, static_cast<int64_t>(Milliseconds * 1000));   // microseconds
    };
    auto Reached = [&](const std::string& Step) { Result["reached"].Push(Step); };

    try {
        // ---- Phase 2: lexer
        TokenList Tokens;
        Timed("lexer", [&] { Tokens = Tokenize(Request.SourceText); });
        Json TokenArray = Json::MakeArray();
        for (const Token& Item : Tokens) TokenArray.Push(Item.ToJson());
        Result.Set("tokens", TokenArray);
        WriteJsonFile(JoinPath(OutputDirectory, "tokens.json"),
                      Json::Object({{"format", "citu-tokens-v1"}, {"source", Request.FileName}, {"tokens", TokenArray}}));
        Reached("lexer");

        // ---- Phase 2: parser (with the concrete parse tree)
        ParseTreeBuilder Tree;
        Json Ast;
        try {
            Timed("parser", [&] { Ast = Parser(Tokens, &Tree).ParseProgram(); });
        } catch (...) {
            Result.Set("parse_tree", Tree.ToJson());                // the part that was parsed
            throw;
        }
        Result.Set("parse_tree", Tree.ToJson());
        Result.Set("parse_tree_rules", Tree.RuleCount());
        Result.Set("ast_from_parser", Ast);
        Reached("parser");

        // ---- Phase 3: semantic analysis
        Phase = "phase3";
        SemanticAnalyzer Analyzer;
        try {
            Timed("semantic", [&] { Analyzer.CheckProgram(Ast); });
        } catch (...) {
            Result.Set("check_log", Analyzer.CheckLog);
            throw;
        }
        Json SymbolArray = Json::MakeArray();
        for (const Symbol& Entry : Analyzer.Symbols) SymbolArray.Push(Entry.ToJson());
        Result.Set("symbols", SymbolArray);
        Result.Set("scopes", Analyzer.Scopes);
        Result.Set("check_log", Analyzer.CheckLog);
        Result.Set("ast", Ast);
        WriteJsonFile(JoinPath(OutputDirectory, "symbols.json"), Json::Object({{"format", "citu-symbols-v1"},
                                                                               {"source", Request.FileName},
                                                                               {"scopes", Analyzer.Scopes},
                                                                               {"symbols", SymbolArray}}));
        // The annotated AST is a Phase 3 output, so it is saved as soon as the checks pass.
        WriteJsonFile(JoinPath(OutputDirectory, "ast.json"),
                      Json::Object({{"format", "citu-ast-v1"}, {"source", Request.FileName}, {"root", Ast}}));
        Reached("semantic");

        // ---- Phases 4 and 5: every optimization level, so they can be compared
        Phase = "phase4";
        Json Levels = Json::MakeArray();
        IrResult Chosen;
        for (int Level = 0; Level <= 3; ++Level) {
            IrResult Ir;
            Timed("ir_O" + std::to_string(Level), [&] { Ir = CompileIr(Ast, Analyzer.Symbols, Level); });
            Levels.Push(Json::Object({{"level", Level},
                                      {"format", Level == 3 ? "citu-vm-v2" : "citu-vm-v1"},
                                      {"size", static_cast<int64_t>(Ir.Code.size())},
                                      {"max_stack", Ir.MaxStack},
                                      {"instructions", CodeToJson(Ir.Code)},
                                      {"listing", ListingText(Ir.Code)},
                                      {"report", Ir.Report}}));
            if (Level == Request.Level) Chosen = Ir;
        }
        Json Stages = Json::MakeArray();
        for (const auto& Stage : Chosen.Stages)
            Stages.Push(Json::Object({{"name", Stage.first}, {"size", static_cast<int64_t>(Stage.second.size())},
                                      {"listing", ListingText(Stage.second)}}));
        Result.Set("ir", Json::Object({{"levels", Levels}, {"stages", Stages}}));

        // Backpatching, as the two Phase 4 generators did it. -O1 is shown before
        // the peephole pass renumbers the code.
        CodeGenerator PlainGenerator;
        PlainGenerator.SymbolTypes = SymbolTypeMap(Analyzer.Symbols);
        PlainGenerator.GenerateProgram(Ast);
        AstOptimizer TreeOptimizer;
        OptimizingGenerator JumpGenerator;
        JumpGenerator.SymbolTypes = PlainGenerator.SymbolTypes;
        InstructionList BeforePeephole = JumpGenerator.GenerateProgram(TreeOptimizer.OptimizeProgram(Ast));
        Result.Set("backpatching",
                   Json::Object({{"O0", Json::Object({{"patches", PlainGenerator.BackpatchLog}, {"labels", PlainGenerator.LabelTable()}})},
                                 {"O1", Json::Object({{"patches", JumpGenerator.BackpatchLog},
                                                      {"labels", JumpGenerator.LabelTable()},
                                                      {"listing", ListingText(BeforePeephole)}})}}));

        Json Variables = Json::MakeArray();
        for (const Symbol& Entry : Analyzer.Symbols)
            Variables.Push(Json::Object({{"symbol_id", Entry.SymbolId}, {"name", Entry.Name}, {"datatype", Entry.DataType}}));
        Json IrFile = Json::Object({{"format", Request.Level == 3 ? "citu-vm-v2" : "citu-vm-v1"},
                                    {"source", Request.FileName},
                                    {"optimized", Request.Level > 0},
                                    {"opt_level", Request.Level},
                                    {"max_stack", Chosen.MaxStack},
                                    {"variables", Variables},
                                    {"instructions", CodeToJson(Chosen.Code)}});
        if (!Chosen.Report.IsNull()) IrFile.Set("optimization", Chosen.Report);
        WriteJsonFile(JoinPath(OutputDirectory, "ir.json"), IrFile);
        Reached("codegen");

        // ---- Phase 5 analyses, drawn on the code Optimizer 1 starts from (citu-vm-v1)
        Phase = "phase5";
        const InstructionList& Analysed = Chosen.Stages.size() > 1 ? Chosen.Stages[1].second : Chosen.Stages[0].second;
        Json Facts, Liveness, Scratch = Json::MakeObject();
        PropagateConstants(Analysed, Scratch, &Facts);
        RemoveDeadUpdates(Analysed, Scratch, &Liveness);
        Result.Set("cfg", Json::Object({{"stage", Chosen.Stages.size() > 1 ? Chosen.Stages[1].first : Chosen.Stages[0].first},
                                        {"blocks", BuildControlFlowGraph(Analysed).ToJson(Analysed)},
                                        {"constants", Facts},
                                        {"liveness", Liveness},
                                        {"final_blocks", BuildControlFlowGraph(Chosen.Code).ToJson(Chosen.Code)}}));
        Reached("optimizer");

        // ---- Phase 6: emit, assemble, link
        Phase = "phase6";
        BuildResult Built;
        Timed("backend", [&] {
            Built = BuildExecutable(Chosen.Code, SymbolArray, OutputDirectory, Name, Request.FileName);
        });
        Result.Set("assembly", Built.AssemblyText);
        Result.Set("object", ObjectDetails(*Built.Object));
        Result.Set("object_dump", Join(DumpObject(*Built.Object), "\n"));
        Result.Set("link_map", Built.LinkResult->MapText(Name + ".cxe"));
        Image Program(Built.Executable);
        Result.Set("executable_dump", Join(DumpExecutable(Program, Name + ".cxe"), "\n"));
        std::string LibraryFolder = JoinPath(Request.BuildRoot, "lib");
        Result.Set("runtime_dump",
                   Join(DumpObject(ObjectFile::FromBytes(ToBytes(ReadFile(JoinPath(LibraryFolder, "crt0.cobj"))), "crt0.cobj")), "\n") +
                       "\n\n" +
                       Join(DumpLibrary(Library::FromBytes(ToBytes(ReadFile(JoinPath(LibraryFolder, "libcitu.clib"))), "libcitu.clib"),
                                        "libcitu.clib"),
                            "\n"));
        Json Pulled = Json::MakeArray();
        for (const auto& Why : Built.LinkResult->Why)
            Pulled.Push(Json::Object({{"member", std::get<0>(Why)}, {"symbol", std::get<1>(Why)}, {"needed_by", std::get<2>(Why)}}));
        Result.Set("link", Json::Object({{"modules", static_cast<int64_t>(Built.LinkResult->Objects.size())},
                                         {"pulled", Pulled},
                                         {"relocations", Built.LinkResult->Applied},
                                         {"text", static_cast<int64_t>(Built.LinkResult->Segments.at(1).second)},
                                         {"rodata", static_cast<int64_t>(Built.LinkResult->Segments.at(2).second)},
                                         {"bss", static_cast<int64_t>(Built.LinkResult->Segments.at(3).second)},
                                         {"entry", "0x" + Hex(Built.LinkResult->AddressOf("_start"))}}));
        Reached("backend");

        // ---- run it on the virtual machine
        Phase = "run";
        RunResult Ran;
        Timed("run", [&] { Ran = RunBytes(Built.Executable, Request.InputText, Request.MaxSteps); });
        WriteFile(JoinPath(OutputDirectory, "output.txt"), Ran.Output);
        Result.Set("run", Json::Object({{"status", Ran.Status}, {"stdout", ValidUtf8(Ran.Output)}, {"stderr", ValidUtf8(Ran.ErrorText)}}));
        Reached("run");
        Result.Set("ok", true);
    } catch (const CituError& Error) {
        Json Diagnostic = Error.ToJson();
        if (Error.Stage == "lexer" || Error.Stage == "parser") Phase = "phase2";
        else if (Error.Stage == "semantic") Phase = "phase3";
        Diagnostic.Set("phase", Phase);
        Result.Set("error", Diagnostic);
        WriteJsonFile(JoinPath(OutputDirectory, "diagnostics.json"),
                      Json::Object({{"status", "error"}, {"source", Request.FileName}, {"diagnostic", Error.ToJson()}}));
    } catch (const std::exception& Problem) {
        Result.Set("error", Json::Object({{"stage", Phase == "phase6" ? "linker" : Phase}, {"message", ValidUtf8(Problem.what())},
                                          {"line", 0}, {"column", 0}, {"phase", Phase}}));
    }

    // ---- every file that was written
    Json Files = Json::MakeArray();
    for (const std::string& Folder : {OutputDirectory, JoinPath(Request.BuildRoot, "lib")}) {
        if (!fs::is_directory(Folder)) continue;
        std::vector<std::string> Paths;
        for (const auto& Entry : fs::directory_iterator(Folder))
            if (Entry.is_regular_file()) Paths.push_back(Entry.path().string());
        std::sort(Paths.begin(), Paths.end());
        for (const std::string& Path : Paths)
            Files.Push(FileEntry(Path, "build/" + BaseName(Folder) + "/" + BaseName(Path)));
    }
    Result.Set("files", Files);
    return Result;
}

}  // namespace Citu
