// =============================================================================
// Phase 6 Code/Toolchain.cpp
// =============================================================================
#include "Toolchain.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "Assembler.hpp"
#include "Emitter.hpp"

#ifndef CITU_RUNTIME_DIR
#define CITU_RUNTIME_DIR "Phase 6 Code/runtime"
#endif

namespace Citu {

std::string CurrentProgramPath;

static const std::vector<std::string> LibraryMembers = {"print", "input", "panic"};

std::string RuntimeDirectory() {
    if (const char* FromEnvironment = std::getenv("CITU_RUNTIME")) return FromEnvironment;
    return CITU_RUNTIME_DIR;
}

std::pair<std::string, std::string> BuildRuntime(const std::string& LibraryDirectory) {
    MakeDirectories(LibraryDirectory);
    std::string Crt0Path = JoinPath(LibraryDirectory, "crt0.cobj");
    std::string LibraryPath = JoinPath(LibraryDirectory, "libcitu.clib");
    std::vector<std::string> Sources = {JoinPath(RuntimeDirectory(), "crt0.casm")};
    for (const std::string& Member : LibraryMembers) Sources.push_back(JoinPath(RuntimeDirectory(), Member + ".casm"));
    double Newest = 0;
    for (const std::string& Source : Sources) {
        if (!FileExists(Source)) throw LinkError("runtime source " + Source + " is missing (set CITU_RUNTIME)");
        Newest = std::max(Newest, ModifiedTime(Source));
    }
    bool Fresh = true;
    for (const std::string& Built : {Crt0Path, LibraryPath})
        Fresh = Fresh && FileExists(Built) && ModifiedTime(Built) >= Newest;
    if (Fresh) return {Crt0Path, LibraryPath};

    WriteFile(Crt0Path, ToText(AssembleText(ReadFile(Sources[0]), "crt0.cobj").ToBytes()));
    Library Archive;
    for (size_t Index = 0; Index < LibraryMembers.size(); ++Index) {
        ObjectFile Member = AssembleText(ReadFile(Sources[Index + 1]), "libcitu.clib(" + LibraryMembers[Index] + ".cobj)");
        Member.MemberName = LibraryMembers[Index] + ".cobj";
        Archive.Members.push_back(Member);
    }
    WriteFile(LibraryPath, ToText(Archive.ToBytes()));
    return {Crt0Path, LibraryPath};
}

BuildResult BuildExecutable(const InstructionList& Code, const Json& Variables, const std::string& OutputDirectory,
                            const std::string& Name, const std::string& SourceName, const std::string& StopAfter, bool Strip,
                            bool Standalone) {
    BuildResult Result;
    std::string AssemblyPath = JoinPath(OutputDirectory, Name + ".casm");
    Result.Paths.push_back({"casm", AssemblyPath});
    Result.AssemblyText = EmitAssembly(Code, SourceName, Variables);
    WriteFile(AssemblyPath, Result.AssemblyText);
    if (StopAfter == "asm") return Result;

    Result.Object = std::make_unique<ObjectFile>(AssembleText(Result.AssemblyText, Name + ".cobj"));
    std::string ObjectPath = JoinPath(OutputDirectory, Name + ".cobj");
    Result.Paths.push_back({"cobj", ObjectPath});
    Bytes ObjectBytes = Result.Object->ToBytes();
    WriteFile(ObjectPath, ToText(ObjectBytes));
    if (StopAfter == "obj") return Result;

    auto Runtime = BuildRuntime(JoinPath(DirName(OutputDirectory), "lib"));
    Result.LinkResult = std::make_unique<Linker>();
    Result.LinkResult->AddObject(ObjectFile::FromBytes(ToBytes(ReadFile(Runtime.first)), "crt0.cobj"));
    Result.LinkResult->AddObject(ObjectFile::FromBytes(ObjectBytes, Name + ".cobj"));
    Result.LinkResult->AddLibrary(Library::FromBytes(ToBytes(ReadFile(Runtime.second)), "libcitu.clib"), "libcitu.clib");
    Result.Executable = Result.LinkResult->Link(Strip);
    std::string ExecutablePath = JoinPath(OutputDirectory, Name + ".cxe");
    std::string MapPath = JoinPath(OutputDirectory, Name + ".map");
    Result.Paths.push_back({"cxe", ExecutablePath});
    Result.Paths.push_back({"map", MapPath});
    WriteFile(ExecutablePath, ToText(Result.Executable));
    WriteFile(MapPath, Result.LinkResult->MapText(Name + ".cxe"));
    if (Standalone) Result.Paths.push_back({"standalone", WriteStandalone(Result.Executable, JoinPath(OutputDirectory, Name))});
    return Result;
}

// Layout: <cvm program bytes> <image> <image size u32> "CITUSTA1"
std::string WriteStandalone(const Bytes& Executable, const std::string& Path) {
    std::string Machine = JoinPath(DirName(CurrentProgramPath.empty() ? "./citu" : CurrentProgramPath), "cvm");
    if (!FileExists(Machine)) throw LinkError("cannot write a standalone file: " + Machine + " was not found");
    Bytes Out = ToBytes(ReadFile(Machine));
    PutBytes(Out, Executable);
    PutU32(Out, static_cast<uint32_t>(Executable.size()));
    PutText(Out, "CITUSTA1");
    WriteFile(Path, ToText(Out));
    chmod(Path.c_str(), 0755);
    return Path;
}

}  // namespace Citu
