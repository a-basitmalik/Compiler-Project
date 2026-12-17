// =============================================================================
// Phase 6 Code/Driver/ObjDumpMain.cpp  -  the `citu-objdump` command
// =============================================================================
//   citu-objdump file.cobj | file.clib | file.cxe
// =============================================================================
#include <iostream>

#include "../ObjDump.hpp"
#include "../../Phase 1 Code/Shared/CituError.hpp"
#include "../../Phase 1 Code/Shared/TextUtils.hpp"

using namespace Citu;

int main(int Count, char** Values) {
    if (Count != 2) {
        std::cerr << "usage: citu-objdump file.cobj|file.clib|file.cxe\n";
        return 2;
    }
    try {
        std::cout << Join(DumpBinary(ToBytes(ReadFile(Values[1])), Values[1]), "\n") << "\n";
    } catch (const std::exception& Problem) {
        std::cerr << "citu-objdump: " << Problem.what() << "\n";
        return 1;
    }
    return 0;
}
