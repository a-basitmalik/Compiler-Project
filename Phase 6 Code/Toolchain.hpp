// =============================================================================
// Phase 6 Code/Toolchain.hpp  -  IR -> assembly -> object -> link -> executable -> run
// =============================================================================
//   EmitAssembly           IR instructions          -> <name>.casm     like gcc -S
//   AssembleText           <name>.casm              -> <name>.cobj     like as
//   BuildRuntime           Phase 6 Code/runtime/*.casm    -> lib/crt0.cobj + lib/libcitu.clib
//   Linker                 crt0 + <name> + libcitu  -> <name>.cxe + <name>.map    like ld
//   Machine (Cvm)          <name>.cxe + input       -> output.txt                 the loader and CPU
//
// The runtime library is rebuilt whenever one of its sources is newer than
// the built library, so editing runtime/*.casm takes effect on the next compile.
// =============================================================================
#pragma once

#include <map>
#include <memory>
#include <string>

#include "../Phase 4 Code/CodeGenerator.hpp"
#include "Linker.hpp"

namespace Citu {

// Folder with crt0.casm, print.casm, input.casm, panic.casm.
// $CITU_RUNTIME, else the folder chosen when the compiler was built.
std::string RuntimeDirectory();

// Assemble crt0 and libcitu if stale. Returns (crt0 path, library path).
std::pair<std::string, std::string> BuildRuntime(const std::string& LibraryDirectory);

struct BuildResult {
    std::vector<std::pair<std::string, std::string>> Paths;   // ("casm", path), ("cobj", ...), ... in order written
    std::string AssemblyText;
    std::unique_ptr<ObjectFile> Object;
    std::unique_ptr<Linker> LinkResult;
    Bytes Executable;
};

// StopAfter: "" (link), "asm" or "obj".
BuildResult BuildExecutable(const InstructionList& Code, const Json& Variables, const std::string& OutputDirectory,
                            const std::string& Name, const std::string& SourceName = "program",
                            const std::string& StopAfter = "", bool Strip = false, bool Standalone = false);

// A single file that runs on its own: the cvm program with the executable image
// appended (the C++ counterpart of Python's --standalone script).
std::string WriteStandalone(const Bytes& Executable, const std::string& Path);

// Path of the running program (for WriteStandalone).
extern std::string CurrentProgramPath;

}  // namespace Citu
