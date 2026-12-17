// =============================================================================
// Presentation/SourceBrowser.cpp
// =============================================================================
#include "SourceBrowser.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace fs = std::filesystem;

namespace Citu {

namespace {

struct FolderInfo {
    const char* Folder;
    const char* Title;
    const char* Summary;
};

const std::vector<FolderInfo> Folders = {
    {"Phase 1 Code", "Phase 1 - Language definition", "Keywords, operators, token kinds and the EBNF grammar."},
    {"Phase 1 Code/Shared", "Phase 1 - Shared helpers", "Used by every phase: the JSON value, errors, text and byte helpers."},
    {"Phase 2 Code", "Phase 2 - Lexer and parser", "Source text to tokens; tokens to the parse tree and the AST (LL(1) recursive descent)."},
    {"Phase 3 Code", "Phase 3 - Semantic analysis", "Scopes, the symbol table and type checking."},
    {"Phase 4 Code", "Phase 4 - Code generation", "AST to stack-machine IR, the verifier, and the -O1 optimizer."},
    {"Phase 5 Code", "Phase 5 - Optimization", "CFG, constant propagation, folding, liveness (-O2) and superinstructions (-O3)."},
    {"Phase 6 Code", "Phase 6 - Back end", "Assembly emitter, assembler, object files, linker, virtual machine, objdump."},
    {"Phase 6 Code/runtime", "Phase 6 - Runtime library", "crt0 and libcitu (print, input, panic) written in CVM assembly."},
    {"Phase 6 Code/Driver", "Phase 6 - Driver", "The citu, cvm, citu-objdump and citu-ld commands."},
    {"Presentation", "Presentation - Citu Studio", "This environment: HTTP server, workspace, artifact collector."},
    {"Presentation/web", "Presentation - web page", "The page in the browser: layout, editor, phase views, tree drawing."},
};

bool IsSourceFile(const std::string& Name) {
    for (const char* Extension : {".hpp", ".cpp", ".ebnf", ".casm", ".py", ".html", ".js", ".css"})
        if (EndsWith(Name, Extension)) return true;
    return Name == "Makefile";
}

// The first comment line after the title line, as a one-line description.
std::string Describe(const std::string& Text) {
    std::vector<std::string> Lines = SplitLines(Text);
    for (size_t Index = 0; Index < Lines.size() && Index < 6; ++Index) {
        std::string Line = Strip(Lines[Index]);
        size_t Dash = Line.find("  -  ");
        if (Dash != std::string::npos) return Line.substr(Dash + 5);
    }
    return "";
}

}  // namespace

Json SourceBrowser::SourceTree() const {
    Json Out = Json::MakeArray();
    for (const FolderInfo& Info : Folders) {
        std::string Path = JoinPath(Root, Info.Folder);
        if (!fs::is_directory(Path)) continue;
        std::vector<std::string> Names;
        for (const auto& Entry : fs::directory_iterator(Path))
            if (Entry.is_regular_file() && IsSourceFile(Entry.path().filename().string()))
                Names.push_back(Entry.path().filename().string());
        std::sort(Names.begin(), Names.end());
        Json Files = Json::MakeArray();
        for (const std::string& Name : Names) {
            std::string Text = ReadFile(JoinPath(Path, Name));
            std::string Description = Describe(Text);
            if (Description.empty() && EndsWith(Name, ".cpp")) Description = "implementation of " + Name.substr(0, Name.size() - 4) + ".hpp";
            Files.Push(Json::Object({{"path", std::string(Info.Folder) + "/" + Name},
                                     {"name", Name},
                                     {"lines", static_cast<int64_t>(SplitLines(Text).size())},
                                     {"description", Description}}));
        }
        Out.Push(Json::Object({{"folder", Info.Folder}, {"title", Info.Title}, {"summary", Info.Summary}, {"files", Files}}));
    }
    if (FileExists(JoinPath(Root, "Makefile")))
        Out.Push(Json::Object({{"folder", "."}, {"title", "Build"}, {"summary", "How everything is compiled."},
                               {"files", Json::Array({Json::Object({{"path", "Makefile"}, {"name", "Makefile"},
                                                                    {"lines", static_cast<int64_t>(SplitLines(ReadFile(JoinPath(Root, "Makefile"))).size())},
                                                                    {"description", "make, make test, make ide"}})})}}));
    return Out;
}

std::string SourceBrowser::ReadListedFile(const std::string& RelativePath) const {
    if (RelativePath.find("..") != std::string::npos) throw std::runtime_error("not a listed source file");
    Json Tree = SourceTree();
    for (const Json& Folder : Tree.Items())
        for (const Json& File : Folder["files"].Items())
            if (File["path"].AsString() == RelativePath) return ReadFile(JoinPath(Root, RelativePath));
    throw std::runtime_error("not a listed source file: " + RelativePath);
}

}  // namespace Citu
