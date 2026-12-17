// =============================================================================
// Phase 1 Code/Shared/ByteIo.hpp  -  little-endian reading and writing of binary files
// =============================================================================
// The object files (.cobj), libraries (.clib) and executables (.cxe) are all
// little-endian. These helpers play the part of Python's struct.pack and
// struct.unpack_from in the Python version of the compiler.
// =============================================================================
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace Citu {

using Bytes = std::vector<uint8_t>;

inline void PutU8(Bytes& Out, uint32_t Value) { Out.push_back(static_cast<uint8_t>(Value & 0xFF)); }
inline void PutU16(Bytes& Out, uint32_t Value) {
    PutU8(Out, Value);
    PutU8(Out, Value >> 8);
}
inline void PutU32(Bytes& Out, uint32_t Value) {
    for (int Shift = 0; Shift < 32; Shift += 8) PutU8(Out, Value >> Shift);
}
inline void PutI32(Bytes& Out, int32_t Value) { PutU32(Out, static_cast<uint32_t>(Value)); }
inline void PutBytes(Bytes& Out, const Bytes& Data) { Out.insert(Out.end(), Data.begin(), Data.end()); }
inline void PutText(Bytes& Out, const std::string& Text) { Out.insert(Out.end(), Text.begin(), Text.end()); }

// Reading throws std::out_of_range when the data is too short (Python: struct.error).
inline uint32_t GetU8(const Bytes& Data, size_t At) {
    if (At + 1 > Data.size()) throw std::out_of_range("unpack requires more bytes");
    return Data[At];
}
inline uint32_t GetU16(const Bytes& Data, size_t At) { return GetU8(Data, At) | (GetU8(Data, At + 1) << 8); }
inline uint32_t GetU32(const Bytes& Data, size_t At) {
    if (At + 4 > Data.size()) throw std::out_of_range("unpack requires more bytes");
    return static_cast<uint32_t>(Data[At]) | (static_cast<uint32_t>(Data[At + 1]) << 8) |
           (static_cast<uint32_t>(Data[At + 2]) << 16) | (static_cast<uint32_t>(Data[At + 3]) << 24);
}
inline int32_t GetI32(const Bytes& Data, size_t At) { return static_cast<int32_t>(GetU32(Data, At)); }
inline void SetU32(Bytes& Data, size_t At, uint32_t Value) {
    for (int Index = 0; Index < 4; ++Index) Data.at(At + static_cast<size_t>(Index)) = static_cast<uint8_t>(Value >> (8 * Index));
}

inline Bytes Slice(const Bytes& Data, size_t From, size_t Count) {
    if (From >= Data.size()) return {};
    size_t End = std::min(Data.size(), From + Count);
    return Bytes(Data.begin() + static_cast<long>(From), Data.begin() + static_cast<long>(End));
}
inline Bytes ToBytes(const std::string& Text) { return Bytes(Text.begin(), Text.end()); }
inline std::string ToText(const Bytes& Data) { return std::string(Data.begin(), Data.end()); }

}  // namespace Citu
