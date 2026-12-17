// =============================================================================
// Phase 1 Code/Shared/TextUtils.hpp  -  small text, file and number helpers
// =============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Citu {

// ---- UTF-8 ------------------------------------------------------------------
// The lexer works on code points so that columns count characters, as the
// Python compiler does, even when a string literal holds non-ASCII text.
std::u32string DecodeUtf8(const std::string& Text);
std::string EncodeUtf8(const std::u32string& Text);
std::string EncodeUtf8(char32_t CodePoint);

// ---- Python-style formatting ---------------------------------------------------
// repr() of a string: 'text' in single quotes (double quotes when the text has a ' and no ").
std::string PyRepr(const std::string& Text);
std::string PadLeft(const std::string& Text, size_t Width);     // f"{x:>Width}"
std::string PadRight(const std::string& Text, size_t Width);    // f"{x:<Width}"
std::string Hex(uint64_t Value, int Digits = 0);                // lower case, zero padded to Digits
std::string RightStrip(const std::string& Text);
std::string Strip(const std::string& Text);
std::string Join(const std::vector<std::string>& Parts, const std::string& Separator);
std::vector<std::string> SplitLines(const std::string& Text);   // Python str.splitlines()
std::string Upper(const std::string& Text);                       // ASCII upper case
bool StartsWith(const std::string& Text, const std::string& Prefix);
bool EndsWith(const std::string& Text, const std::string& Suffix);

// ---- numbers --------------------------------------------------------------------
// Python's int(a / b): true division, then truncation toward zero.
int64_t PythonTruncatedDivide(int64_t Left, int64_t Right);
// a - b * int(a / b), the remainder Citu uses (its sign follows the left side).
int64_t PythonTruncatedModulo(int64_t Left, int64_t Right);
// Arithmetic that reports overflow of the 64-bit range instead of wrapping silently.
bool CheckedAdd(int64_t Left, int64_t Right, int64_t& Result);
bool CheckedSubtract(int64_t Left, int64_t Right, int64_t& Result);
bool CheckedMultiply(int64_t Left, int64_t Right, int64_t& Result);

// ---- files ---------------------------------------------------------------------
std::string ReadFile(const std::string& Path);                   // throws when it cannot be read
void WriteFile(const std::string& Path, const std::string& Data);
bool FileExists(const std::string& Path);
void MakeDirectories(const std::string& Path);
void RemoveFile(const std::string& Path);
double ModifiedTime(const std::string& Path);
std::string BaseName(const std::string& Path);
std::string DirName(const std::string& Path);
std::string StemName(const std::string& Path);                   // base name without the extension
std::string JoinPath(const std::string& Left, const std::string& Right);

// ---- checksums -------------------------------------------------------------------
uint32_t Crc32(const uint8_t* Data, size_t Length);              // same value as Python zlib.crc32

}  // namespace Citu
