// =============================================================================
// Phase 6 Code/Cvm.hpp  -  the Citu Virtual Machine and executable loader
// =============================================================================
// This is the target machine. The assembler, linker and objdump take the
// instruction table from here.
//
// Machine
//   * one flat byte memory, 32-bit little-endian words, absolute addresses
//   * page 0 (below 0x1000) is never mapped, so a null address faults
//   * an operand stack for values and a separate call stack for return addresses
//   * ints are 32-bit two's complement; DIV / MOD truncate toward zero and trap on 0
//   * every instruction is 1 opcode byte, followed by its operand (if any)
//
//   op    name    operand  stack          effect
//   0x01  PUSH    i32      -- v           push the constant (or a relocated address)
//   0x02  LOAD    a32      -- v           push the word at address a
//   0x03  STORE   a32      v --           word at a = v
//   0x04  LOADB   -        a -- b         push the byte at address a
//   0x05  STOREB  -        a b --         byte at a = b
//   0x06  DUP / 0x07 DROP / 0x08 SWAP
//   0x10  ADD SUB MUL DIV MOD (0x10-0x14)  a b -- a?b
//   0x15  NEG     0x16 NOT
//   0x18  LT LE GT GE EQ NE (0x18-0x1d)    a b -- 1/0
//   0x20  JMP a32   0x21 JZ a32   0x22 JNZ a32   0x23 CALL a32   0x24 RET
//   0x25  ADDM    a32 i32                 word at a += i   (++, --, ADD_TO)
//   0x30  SYS     u8                      0 exit(v)  1 putc(v)  2 getc -> c or -1  3 putc to stderr
//
// Executable file (.cxe)
//   header   magic "CITUEXE\0", version u16, segment count u16, entry u32, crc32 u32, flags u32
//   segments flags u32 (R=1 W=2 X=4), vaddr u32, file size u32, memory size u32, then the bytes
//   symbols  (optional, removed by --strip) count u32, then address u32, length u8, name
// The crc32 covers every byte after the header, so a damaged file is refused.
// =============================================================================
#pragma once

#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../Phase 1 Code/Shared/ByteIo.hpp"

namespace Citu {

struct OpcodeInfo {
    std::string Name;
    uint8_t Code;
    std::string OperandKinds;    // "i" signed 32, "a" address 32, "b" byte
};

const std::vector<OpcodeInfo>& OpcodeTable();
const OpcodeInfo* FindOpcode(const std::string& UpperName);
const OpcodeInfo* FindOpcode(uint8_t Code);
int InstructionSize(const std::string& OperandKinds);   // 1 + operand bytes

constexpr char ExeMagic[] = "CITUEXE";                   // + a 0 byte: 8 bytes
constexpr uint32_t ExeVersion = 1;
constexpr size_t ExeHeaderSize = 24;                     // <8sHHIII
constexpr uint32_t FlagRead = 1, FlagWrite = 2, FlagExecute = 4;

int32_t Wrap32(int64_t Value);                           // keep inside 32-bit two's complement

struct LoadError : std::runtime_error { using std::runtime_error::runtime_error; };
struct Fault : std::runtime_error { using std::runtime_error::runtime_error; };   // a trap

struct Segment {
    uint32_t Flags = 0;
    uint32_t Address = 0;
    Bytes Data;
    uint32_t MemorySize = 0;
};

class Image {
public:
    explicit Image(const Bytes& Data);                   // throws LoadError
    uint32_t Entry = 0;
    uint32_t Flags = 0;
    std::vector<Segment> Segments;
    std::vector<std::pair<uint32_t, std::string>> Symbols;   // sorted by (address, name)

    std::string Where(int64_t Pc) const;                 // "main+0x14" or "0x1014"
};

class Machine {
public:
    using ReadByte = std::function<int()>;               // a byte, or -1 at end of input
    using WriteBytes = std::function<void(const std::string&)>;

    Machine(const Image& Program, ReadByte Read, WriteBytes Write, WriteBytes Error);
    int64_t Run(int64_t MaxSteps = 0);                   // the exit status; throws Fault
    int64_t Steps = 0;

private:
    void Check(int64_t Address, int64_t Count, bool Writing) const;
    int32_t Load32(int64_t Address) const;
    void Store32(int64_t Address, int64_t Value);
    static int64_t Binary(const std::string& Name, int64_t A, int64_t B);

    const Image& Program;
    Bytes Memory;
    int64_t Low = 0;
    std::vector<std::pair<int64_t, int64_t>> Writable, CodeRanges;
    ReadByte Read;
    WriteBytes Write, Error;
};

struct RunResult {
    int64_t Status = 0;
    std::string Output;
    std::string ErrorText;
};

// Load and run an executable with a fixed input text (Python run_bytes).
RunResult RunBytes(const Bytes& Executable, const std::string& Input, int64_t MaxSteps = 0);

// Python's f"{value:x}" (a minus sign for negative values).
std::string SignedHex(int64_t Value);

}  // namespace Citu
