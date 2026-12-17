// =============================================================================
// Phase 1 Code/Shared/TextUtils.cpp
// =============================================================================
#include "TextUtils.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace Citu {

// ---- UTF-8 ------------------------------------------------------------------
std::u32string DecodeUtf8(const std::string& Text) {
    std::u32string Out;
    size_t Index = 0;
    while (Index < Text.size()) {
        unsigned char Lead = static_cast<unsigned char>(Text[Index]);
        int Extra = Lead < 0x80 ? 0 : (Lead >> 5) == 0x6 ? 1 : (Lead >> 4) == 0xE ? 2 : (Lead >> 3) == 0x1E ? 3 : -1;
        if (Extra < 0 || Index + static_cast<size_t>(Extra) >= Text.size()) {
            Out += U'�';                         // invalid byte: the replacement character
            ++Index;
            continue;
        }
        char32_t CodePoint = Extra == 0 ? Lead : Extra == 1 ? (Lead & 0x1F) : Extra == 2 ? (Lead & 0x0F) : (Lead & 0x07);
        bool Valid = true;
        for (int Step = 1; Step <= Extra; ++Step) {
            unsigned char Next = static_cast<unsigned char>(Text[Index + static_cast<size_t>(Step)]);
            if ((Next & 0xC0) != 0x80) { Valid = false; break; }
            CodePoint = (CodePoint << 6) | (Next & 0x3F);
        }
        if (!Valid) { Out += U'�'; ++Index; continue; }
        Out += CodePoint;
        Index += static_cast<size_t>(Extra) + 1;
    }
    return Out;
}

std::string EncodeUtf8(char32_t CodePoint) {
    std::string Out;
    if (CodePoint < 0x80) {
        Out += static_cast<char>(CodePoint);
    } else if (CodePoint < 0x800) {
        Out += static_cast<char>(0xC0 | (CodePoint >> 6));
        Out += static_cast<char>(0x80 | (CodePoint & 0x3F));
    } else if (CodePoint < 0x10000) {
        Out += static_cast<char>(0xE0 | (CodePoint >> 12));
        Out += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
        Out += static_cast<char>(0x80 | (CodePoint & 0x3F));
    } else {
        Out += static_cast<char>(0xF0 | (CodePoint >> 18));
        Out += static_cast<char>(0x80 | ((CodePoint >> 12) & 0x3F));
        Out += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
        Out += static_cast<char>(0x80 | (CodePoint & 0x3F));
    }
    return Out;
}

std::string EncodeUtf8(const std::u32string& Text) {
    std::string Out;
    for (char32_t CodePoint : Text) Out += EncodeUtf8(CodePoint);
    return Out;
}

// ---- Python-style formatting ---------------------------------------------------
namespace {
// Code points Python's str.isprintable() rejects (control, format, separators other than ' ').
bool IsPrintable(char32_t C) {
    if (C < 0x20 || C == 0x7F || (C >= 0x80 && C <= 0xA0) || C == 0xAD) return false;
    if (C == 0x1680 || (C >= 0x2000 && C <= 0x200F) || (C >= 0x2028 && C <= 0x202F)) return false;
    if ((C >= 0x205F && C <= 0x206F) || C == 0x3000 || C == 0xFEFF || (C >= 0xD800 && C <= 0xDFFF)) return false;
    if (C == 0xFFF9 || C == 0xFFFA || C == 0xFFFB) return false;
    return true;
}
}  // namespace

std::string PyRepr(const std::string& Text) {
    std::u32string Chars = DecodeUtf8(Text);
    bool HasSingle = Text.find('\'') != std::string::npos, HasDouble = Text.find('"') != std::string::npos;
    char Quote = (HasSingle && !HasDouble) ? '"' : '\'';
    std::string Out(1, Quote);
    for (char32_t C : Chars) {
        if (C == static_cast<char32_t>(Quote) || C == U'\\') { Out += '\\'; Out += static_cast<char>(C); }
        else if (C == U'\n') Out += "\\n";
        else if (C == U'\r') Out += "\\r";
        else if (C == U'\t') Out += "\\t";
        else if (!IsPrintable(C)) {
            char Buffer[16];
            if (C < 0x100) std::snprintf(Buffer, sizeof Buffer, "\\x%02x", static_cast<unsigned>(C));
            else if (C < 0x10000) std::snprintf(Buffer, sizeof Buffer, "\\u%04x", static_cast<unsigned>(C));
            else std::snprintf(Buffer, sizeof Buffer, "\\U%08x", static_cast<unsigned>(C));
            Out += Buffer;
        } else {
            Out += EncodeUtf8(C);
        }
    }
    return Out + Quote;
}

namespace {
size_t DisplayLength(const std::string& Text) { return DecodeUtf8(Text).size(); }
}  // namespace

std::string PadLeft(const std::string& Text, size_t Width) {
    size_t Length = DisplayLength(Text);
    return Length >= Width ? Text : std::string(Width - Length, ' ') + Text;
}

std::string PadRight(const std::string& Text, size_t Width) {
    size_t Length = DisplayLength(Text);
    return Length >= Width ? Text : Text + std::string(Width - Length, ' ');
}

std::string Hex(uint64_t Value, int Digits) {
    char Buffer[32];
    std::snprintf(Buffer, sizeof Buffer, "%0*llx", Digits, static_cast<unsigned long long>(Value));
    return Buffer;
}

std::string RightStrip(const std::string& Text) {
    size_t End = Text.find_last_not_of(" \t\r\n\v\f");
    return End == std::string::npos ? "" : Text.substr(0, End + 1);
}

std::string Strip(const std::string& Text) {
    size_t Begin = Text.find_first_not_of(" \t\r\n\v\f");
    if (Begin == std::string::npos) return "";
    size_t End = Text.find_last_not_of(" \t\r\n\v\f");
    return Text.substr(Begin, End - Begin + 1);
}

std::string Join(const std::vector<std::string>& Parts, const std::string& Separator) {
    std::string Out;
    for (size_t Index = 0; Index < Parts.size(); ++Index) {
        if (Index) Out += Separator;
        Out += Parts[Index];
    }
    return Out;
}

std::vector<std::string> SplitLines(const std::string& Text) {
    std::vector<std::string> Lines;
    std::string Current;
    for (size_t Index = 0; Index < Text.size(); ++Index) {
        char C = Text[Index];
        if (C == '\n' || C == '\r' || C == '\v' || C == '\f' || C == '\x1c' || C == '\x1d' || C == '\x1e') {
            Lines.push_back(Current);
            Current.clear();
            if (C == '\r' && Index + 1 < Text.size() && Text[Index + 1] == '\n') ++Index;
        } else {
            Current += C;
        }
    }
    if (!Current.empty()) Lines.push_back(Current);
    return Lines;
}

bool StartsWith(const std::string& Text, const std::string& Prefix) {
    return Text.size() >= Prefix.size() && Text.compare(0, Prefix.size(), Prefix) == 0;
}

bool EndsWith(const std::string& Text, const std::string& Suffix) {
    return Text.size() >= Suffix.size() && Text.compare(Text.size() - Suffix.size(), Suffix.size(), Suffix) == 0;
}

// ---- numbers --------------------------------------------------------------------
int64_t PythonTruncatedDivide(int64_t Left, int64_t Right) {
    // Python divides two ints that fit in 53 bits as doubles, which is what
    // the Citu compiler's int(a / b) relies on; larger values use long double.
    const int64_t Exact = int64_t(1) << 53;
    long double Quotient;
    if (Left > -Exact && Left < Exact && Right > -Exact && Right < Exact)
        Quotient = static_cast<long double>(static_cast<double>(Left) / static_cast<double>(Right));
    else
        Quotient = static_cast<long double>(Left) / static_cast<long double>(Right);
    Quotient = std::trunc(Quotient);
    if (Quotient >= 9.2233720368547758e18L || Quotient < -9.2233720368547758e18L)
        throw std::overflow_error("integer too large");
    return static_cast<int64_t>(Quotient);
}

int64_t PythonTruncatedModulo(int64_t Left, int64_t Right) {
    int64_t Product, Result;
    if (!CheckedMultiply(Right, PythonTruncatedDivide(Left, Right), Product) || !CheckedSubtract(Left, Product, Result))
        throw std::overflow_error("integer too large");
    return Result;
}

bool CheckedAdd(int64_t Left, int64_t Right, int64_t& Result) { return !__builtin_add_overflow(Left, Right, &Result); }
bool CheckedSubtract(int64_t Left, int64_t Right, int64_t& Result) { return !__builtin_sub_overflow(Left, Right, &Result); }
bool CheckedMultiply(int64_t Left, int64_t Right, int64_t& Result) { return !__builtin_mul_overflow(Left, Right, &Result); }

// ---- files ---------------------------------------------------------------------
std::string ReadFile(const std::string& Path) {
    std::ifstream Stream(Path, std::ios::binary);
    if (!Stream) throw std::runtime_error("cannot read " + Path);
    std::ostringstream Buffer;
    Buffer << Stream.rdbuf();
    return Buffer.str();
}

void WriteFile(const std::string& Path, const std::string& Data) {
    std::ofstream Stream(Path, std::ios::binary | std::ios::trunc);
    if (!Stream) throw std::runtime_error("cannot write " + Path);
    Stream.write(Data.data(), static_cast<std::streamsize>(Data.size()));
}

bool FileExists(const std::string& Path) {
    struct stat Info;
    return stat(Path.c_str(), &Info) == 0;
}

void MakeDirectories(const std::string& Path) {
    if (Path.empty() || FileExists(Path)) return;
    MakeDirectories(DirName(Path));
    if (mkdir(Path.c_str(), 0755) != 0 && errno != EEXIST) throw std::runtime_error("cannot create " + Path);
}

void RemoveFile(const std::string& Path) { std::remove(Path.c_str()); }

double ModifiedTime(const std::string& Path) {
    struct stat Info;
    if (stat(Path.c_str(), &Info) != 0) return 0;
#ifdef __APPLE__
    return static_cast<double>(Info.st_mtimespec.tv_sec) + Info.st_mtimespec.tv_nsec / 1e9;
#else
    return static_cast<double>(Info.st_mtim.tv_sec) + Info.st_mtim.tv_nsec / 1e9;
#endif
}

std::string BaseName(const std::string& Path) {
    size_t Slash = Path.find_last_of('/');
    return Slash == std::string::npos ? Path : Path.substr(Slash + 1);
}

std::string DirName(const std::string& Path) {
    size_t Slash = Path.find_last_of('/');
    if (Slash == std::string::npos) return "";
    return Slash == 0 ? "/" : Path.substr(0, Slash);
}

std::string StemName(const std::string& Path) {
    std::string Base = BaseName(Path);
    size_t Dot = Base.find_last_of('.');
    return (Dot == std::string::npos || Dot == 0) ? Base : Base.substr(0, Dot);
}

std::string JoinPath(const std::string& Left, const std::string& Right) {
    if (Left.empty()) return Right;
    if (!Right.empty() && Right[0] == '/') return Right;
    return Left.back() == '/' ? Left + Right : Left + "/" + Right;
}

// ---- checksums -------------------------------------------------------------------
uint32_t Crc32(const uint8_t* Data, size_t Length) {
    static uint32_t Table[256];
    static bool TableReady = false;
    if (!TableReady) {
        for (uint32_t Index = 0; Index < 256; ++Index) {
            uint32_t Value = Index;
            for (int Bit = 0; Bit < 8; ++Bit) Value = (Value & 1) ? 0xEDB88320u ^ (Value >> 1) : Value >> 1;
            Table[Index] = Value;
        }
        TableReady = true;
    }
    uint32_t Crc = 0xFFFFFFFFu;
    for (size_t Index = 0; Index < Length; ++Index) Crc = Table[(Crc ^ Data[Index]) & 0xFF] ^ (Crc >> 8);
    return Crc ^ 0xFFFFFFFFu;
}

std::string Upper(const std::string& Text) {
    std::string Out = Text;
    for (char& C : Out)
        if (C >= 'a' && C <= 'z') C = static_cast<char>(C - 'a' + 'A');
    return Out;
}

}  // namespace Citu
