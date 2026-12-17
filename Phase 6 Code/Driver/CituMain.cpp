// =============================================================================
// Phase 6 Code/Driver/CituMain.cpp  -  the `citu` command (same flags as the original citu.py)
// =============================================================================
//   citu examples/01_basic_io.citu                     all phases up to ir.json
//   citu file.citu --tokens-only | --parse-only | --check-only
//   citu file.citu --show-ir [-O0 .. -O3 | --no-opt]
//   citu file.citu --exe | -S | -c | --run [--input in.txt] [--strip] [--standalone]
//   citu file.citu --out folder
// =============================================================================
#include <cstdio>
#include <iostream>

#include "../../Phase 4 Code/Verifier.hpp"
#include "../Cvm.hpp"
#include "../Toolchain.hpp"
#include "../../Phase 1 Code/Shared/TextUtils.hpp"
#include "Compiler.hpp"

using namespace Citu;

namespace {

struct CommandLine {
    std::string File, OutputRoot, InputFile;
    bool TokensOnly = false, ParseOnly = false, CheckOnly = false, ShowIr = false, NoOpt = false;
    bool Exe = false, AsmOnly = false, ObjOnly = false, Run = false, Strip = false, Standalone = false;
    int Level = 3;
};

const char* UsageText =
    "usage: citu [-h] [--tokens-only] [--parse-only] [--check-only] [--show-ir] [--no-opt] [-O {0,1,2,3}]\n"
    "            [--out OUT] [--exe] [-S] [-c] [--run] [--input INPUT] [--strip] [--standalone]\n"
    "            file\n";

int UsageError(const std::string& Message) {
    std::cerr << UsageText << "citu: error: " << Message << "\n";
    return 2;
}

// Returns -1 when the arguments are fine, otherwise the exit status.
int ParseCommandLine(int Count, char** Values, CommandLine& Out) {
    for (int Index = 1; Index < Count; ++Index) {
        std::string Argument = Values[Index];
        auto NeedValue = [&](std::string& Into) {
            if (Index + 1 >= Count) return false;
            Into = Values[++Index];
            return true;
        };
        if (Argument == "-h" || Argument == "--help") {
            std::cout << UsageText << "\nCitu compiler (lexer, parser, semantic analyzer, code generator, optimizers, "
                                      "assembler, linker and virtual machine) - C++ edition\n";
            return 0;
        }
        if (Argument == "--tokens-only") Out.TokensOnly = true;
        else if (Argument == "--parse-only") Out.ParseOnly = true;
        else if (Argument == "--check-only") Out.CheckOnly = true;
        else if (Argument == "--show-ir") Out.ShowIr = true;
        else if (Argument == "--no-opt") Out.NoOpt = true;
        else if (Argument == "--exe") Out.Exe = true;
        else if (Argument == "-S") Out.AsmOnly = true;
        else if (Argument == "-c") Out.ObjOnly = true;
        else if (Argument == "--run") Out.Run = true;
        else if (Argument == "--strip") Out.Strip = true;
        else if (Argument == "--standalone") Out.Standalone = true;
        else if (Argument == "--out") { if (!NeedValue(Out.OutputRoot)) return UsageError("argument --out: expected one argument"); }
        else if (Argument == "--input") { if (!NeedValue(Out.InputFile)) return UsageError("argument --input: expected one argument"); }
        else if (StartsWith(Argument, "-O")) {
            std::string Level = Argument.substr(2);
            if (Level.empty() && !NeedValue(Level)) return UsageError("argument -O: expected one argument");
            if (Level != "0" && Level != "1" && Level != "2" && Level != "3")
                return UsageError("argument -O: invalid choice: '" + Level + "' (choose from 0, 1, 2, 3)");
            Out.Level = Level[0] - '0';
        } else if (!Argument.empty() && Argument[0] == '-' && Argument != "-") {
            return UsageError("unrecognized arguments: " + Argument);
        } else if (Out.File.empty()) {
            Out.File = Argument;
        } else {
            return UsageError("unrecognized arguments: " + Argument);
        }
    }
    if (Out.File.empty()) return UsageError("the following arguments are required: file");
    return -1;
}

// Phase 6: assembly, object file, link, executable and (with --run) the run itself.
int BuildAndRun(const CommandLine& Args, const InstructionList& Code, const std::string& OutputDirectory) {
    std::string Name = BaseName(OutputDirectory);
    Json Variables = Json::Parse(ReadFile(JoinPath(OutputDirectory, "symbols.json")))["symbols"];
    std::string Stop = Args.AsmOnly ? "asm" : Args.ObjOnly ? "obj" : "";
    for (const char* Extension : {".casm", ".cobj", ".cxe", ".map", ""}) RemoveFile(JoinPath(OutputDirectory, Name + Extension));
    BuildResult Built;
    try {
        Built = BuildExecutable(Code, Variables, OutputDirectory, Name, BaseName(Args.File), Stop, Args.Strip, Args.Standalone);
    } catch (const CituError& Error) {
        std::cerr << Args.File << ": " << Error.Stage << " error: " << Error.Message << "\n";
        return 1;
    } catch (const LinkError& Error) {
        std::cerr << Args.File << ": linker error: " << Error.what() << "\n";
        return 1;
    }
    std::string Relative = RelativePath(OutputDirectory);
    std::vector<std::string> Written;
    for (const auto& Entry : Built.Paths) Written.push_back(Relative + "/" + BaseName(Entry.second));
    std::cout << "wrote " << Join(Written, ", ") << "\n";
    if (Built.LinkResult) {
        const Linker& Ln = *Built.LinkResult;
        std::cout << "linked " << Ln.Objects.size() << " modules (" << Ln.Why.size() << " from libcitu.clib), " << Ln.Applied
                  << " relocations; text " << Ln.Segments.at(1).second << " B, rodata " << Ln.Segments.at(2).second
                  << " B, bss " << Ln.Segments.at(3).second << " B, entry _start = 0x" << Hex(Ln.AddressOf("_start")) << "\n";
    }
    if (!Args.Run || !Stop.empty()) return 0;

    std::string InputText;
    bool FromFile = !Args.InputFile.empty();
    if (FromFile) InputText = ReadFile(Args.InputFile);
    size_t Next = 0;
    auto Read = [&]() -> int {
        if (FromFile) return Next < InputText.size() ? static_cast<unsigned char>(InputText[Next++]) : -1;
        int C = std::getchar();
        return C == EOF ? -1 : C;
    };
    std::string Captured;
    auto Write = [&](const std::string& Text) {
        Captured += Text;
        std::cout << Text << std::flush;
    };
    auto Error = [&](const std::string& Text) { std::cerr << Text << std::flush; };
    std::cout << "---- running " << BaseName(Built.Paths[2].second) << " ----" << std::endl;
    int64_t Status = 0;
    try {
        Image Program(Built.Executable);
        Machine Cpu(Program, Read, Write, Error);
        Status = Cpu.Run();
    } catch (const Fault& Trap) {
        std::cout << std::flush;
        std::cerr << "runtime error: " << Trap.what() << "\n";
        Status = 1;
    }
    WriteFile(JoinPath(OutputDirectory, "output.txt"), Captured);
    std::cout << "---- exit status " << Status << "; output saved to " << Relative << "/output.txt ----" << std::endl;
    return static_cast<int>(Status);
}

}  // namespace

int main(int Count, char** Values) {
    CurrentProgramPath = Values[0];
    CommandLine Args;
    int Status = ParseCommandLine(Count, Values, Args);
    if (Status >= 0) return Status;

    CompileOptions Options;
    Options.OutputRoot = Args.OutputRoot;
    Options.TokensOnly = Args.TokensOnly;
    Options.ParseOnly = Args.ParseOnly;
    Options.CheckOnly = Args.CheckOnly;
    Options.Optimize = !Args.NoOpt;
    Options.Level = Args.Level;
    CompileOutcome Outcome;
    try {
        Outcome = CompileFile(Args.File, Options);
    } catch (const std::exception& Problem) {
        std::cerr << "citu: " << Problem.what() << "\n";
        return 1;
    }
    std::string Relative = RelativePath(Outcome.OutputDirectory);
    if (!Outcome.Ok) {
        const CituError& Error = *Outcome.Error;
        std::cerr << Args.File << ":" << Error.Line << ":" << Error.Column << ": " << Error.Stage << " error: " << Error.Message << "\n";
        std::cerr << "wrote " << Relative << "/diagnostics.json\n";
        return 1;
    }
    if (Args.TokensOnly) std::cout << "wrote " << Relative << "/tokens.json\n";
    else if (Args.ParseOnly) std::cout << "wrote " << Relative << "/tokens.json and " << Relative << "/ast.json\n";
    else if (Args.CheckOnly)
        std::cout << "wrote " << Relative << "/tokens.json, " << Relative << "/ast.json and " << Relative << "/symbols.json\n";
    else
        std::cout << "wrote " << Relative << "/tokens.json, " << Relative << "/ast.json, " << Relative << "/symbols.json and "
                  << Relative << "/ir.json\n";
    const Json& Report = Outcome.Report;
    if (!Report.IsNull() && Report["level"].AsInt() == 1) {
        std::cout << "optimized: " << Report["instructions_before"].AsInt() << " -> " << Report["instructions_after"].AsInt()
                  << " instructions\n";
    } else if (!Report.IsNull()) {
        const Json& Sizes = Report["sizes"];
        std::vector<std::string> Stages = {std::to_string(Sizes["phase4"].AsInt()) + " (Phase 4)",
                                           std::to_string(Sizes["optimizer1"].AsInt()) + " (Optimizer 1)"};
        if (Sizes.Has("optimizer2")) Stages.push_back(std::to_string(Sizes["optimizer2"].AsInt()) + " (Optimizer 2)");
        std::cout << "optimized: " << Sizes["plain"].AsInt() << " -> " << Join(Stages, " -> ") << " instructions; max stack "
                  << Report["max_stack"]["plain"].AsInt() << " -> " << Report["max_stack"]["final"].AsInt() << "\n";
    }
    bool HasCode = Outcome.HasCode && !Outcome.Code.empty();
    if (Args.ShowIr && HasCode) std::cout << ListingText(Outcome.Code) << "\n";
    if (HasCode && (Args.Exe || Args.AsmOnly || Args.ObjOnly || Args.Run || Args.Standalone))
        return BuildAndRun(Args, Outcome.Code, Outcome.OutputDirectory);
    return 0;
}
