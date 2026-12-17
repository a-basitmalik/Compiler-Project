// =============================================================================
// Phase 6 Code/Driver/CvmMain.cpp  -  the `cvm` command: load and run a .cxe executable
// =============================================================================
//   cvm program.cxe [--output output.txt]
// A standalone file (citu --standalone) is this same program with the image
// appended: <cvm bytes> <image> <image size u32> "CITUSTA1". When that trailer
// is present the embedded image is run and the command line is not needed.
// =============================================================================
#include <cstdio>
#include <iostream>

#include "../Cvm.hpp"
#include "../../Phase 1 Code/Shared/TextUtils.hpp"

using namespace Citu;

static bool EmbeddedImage(const std::string& SelfPath, Bytes& Image) {
    if (!FileExists(SelfPath)) return false;
    Bytes Self = ToBytes(ReadFile(SelfPath));
    if (Self.size() < 12 || ToText(Slice(Self, Self.size() - 8, 8)) != "CITUSTA1") return false;
    uint32_t Size = GetU32(Self, Self.size() - 12);
    if (Size + 12 > Self.size()) return false;
    Image = Slice(Self, Self.size() - 12 - Size, Size);
    return true;
}

int main(int Count, char** Values) {
    std::vector<std::string> Arguments(Values + 1, Values + Count);
    std::string OutputPath;
    for (size_t Index = 0; Index < Arguments.size(); ++Index) {
        if (Arguments[Index] == "--output" && Index + 1 < Arguments.size()) {
            OutputPath = Arguments[Index + 1];
            Arguments.erase(Arguments.begin() + static_cast<long>(Index), Arguments.begin() + static_cast<long>(Index) + 2);
            break;
        }
    }
    Bytes ImageBytes;
    if (!EmbeddedImage(Values[0], ImageBytes)) {
        if (Arguments.size() != 1) {
            std::cerr << "usage: cvm program.cxe [--output output.txt]\n";
            return 2;
        }
        ImageBytes = ToBytes(ReadFile(Arguments[0]));
    }
    try {
        Image Program(ImageBytes);
        std::string Captured;
        Machine Cpu(
            Program, []() -> int { int C = std::getchar(); return C == EOF ? -1 : C; },
            [&](const std::string& Text) { Captured += Text; std::cout << Text << std::flush; },
            [](const std::string& Text) { std::cerr << Text << std::flush; });
        int64_t Status = 0;
        try {
            Status = Cpu.Run();
        } catch (const Fault& Trap) {
            std::cout << std::flush;
            std::cerr << "runtime error: " << Trap.what() << "\n";
            Status = 1;
        }
        if (!OutputPath.empty()) WriteFile(OutputPath, Captured);
        return static_cast<int>(Status);
    } catch (const LoadError& Problem) {
        std::cerr << "cvm: cannot load: " << Problem.what() << "\n";
        return 126;
    }
}
