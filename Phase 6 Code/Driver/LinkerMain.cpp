// =============================================================================
// Phase 6 Code/Driver/LinkerMain.cpp  -  the `citu-ld` command
// =============================================================================
//   citu-ld crt0.cobj prog.cobj build/lib/libcitu.clib -o prog.cxe --map prog.map [--strip]
// =============================================================================
#include <iostream>

#include "../Linker.hpp"
#include "../../Phase 1 Code/Shared/CituError.hpp"
#include "../../Phase 1 Code/Shared/TextUtils.hpp"

using namespace Citu;

int main(int Count, char** Values) {
    std::vector<std::string> Inputs;
    std::string Output = "a.cxe", MapPath;
    bool Strip = false;
    for (int Index = 1; Index < Count; ++Index) {
        std::string Argument = Values[Index];
        if (Argument == "-o" && Index + 1 < Count) Output = Values[++Index];
        else if (Argument == "--map" && Index + 1 < Count) MapPath = Values[++Index];
        else if (Argument == "--strip") Strip = true;
        else Inputs.push_back(Argument);
    }
    if (Inputs.empty()) {
        std::cerr << "usage: citu-ld inputs... [-o OUTPUT] [--map MAP] [--strip]\n";
        return 2;
    }
    try {
        Linker Ln;
        for (const std::string& Path : Inputs) {
            Bytes Data = ToBytes(ReadFile(Path));
            if (IsLibraryData(Data)) Ln.AddLibrary(Library::FromBytes(Data, Path), Path);
            else Ln.AddObject(ObjectFile::FromBytes(Data, Path));
        }
        WriteFile(Output, ToText(Ln.Link(Strip)));
        if (!MapPath.empty()) WriteFile(MapPath, Ln.MapText(Output));
    } catch (const LinkError& Problem) {
        std::cerr << "citu-ld: error: " << Problem.what() << "\n";
        return 1;
    }
    std::cout << "wrote " << Output << "\n";
    return 0;
}
