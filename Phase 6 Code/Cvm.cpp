// =============================================================================
// Phase 6 Code/Cvm.cpp
// =============================================================================
#include "Cvm.hpp"

#include <algorithm>
#include <cstdlib>

#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

const std::vector<OpcodeInfo>& OpcodeTable() {
    static const std::vector<OpcodeInfo> Table = {
        {"PUSH", 0x01, "i"}, {"LOAD", 0x02, "a"}, {"STORE", 0x03, "a"}, {"LOADB", 0x04, ""},  {"STOREB", 0x05, ""},
        {"DUP", 0x06, ""},   {"DROP", 0x07, ""},  {"SWAP", 0x08, ""},   {"ADD", 0x10, ""},    {"SUB", 0x11, ""},
        {"MUL", 0x12, ""},   {"DIV", 0x13, ""},   {"MOD", 0x14, ""},    {"NEG", 0x15, ""},    {"NOT", 0x16, ""},
        {"LT", 0x18, ""},    {"LE", 0x19, ""},    {"GT", 0x1A, ""},     {"GE", 0x1B, ""},     {"EQ", 0x1C, ""},
        {"NE", 0x1D, ""},    {"JMP", 0x20, "a"},  {"JZ", 0x21, "a"},    {"JNZ", 0x22, "a"},   {"CALL", 0x23, "a"},
        {"RET", 0x24, ""},   {"ADDM", 0x25, "ai"}, {"SYS", 0x30, "b"},
    };
    return Table;
}

const OpcodeInfo* FindOpcode(const std::string& UpperName) {
    for (const OpcodeInfo& Info : OpcodeTable())
        if (Info.Name == UpperName) return &Info;
    return nullptr;
}

const OpcodeInfo* FindOpcode(uint8_t Code) {
    for (const OpcodeInfo& Info : OpcodeTable())
        if (Info.Code == Code) return &Info;
    return nullptr;
}

int InstructionSize(const std::string& OperandKinds) {
    int Size = 1;
    for (char Kind : OperandKinds) Size += Kind == 'b' ? 1 : 4;
    return Size;
}

int32_t Wrap32(int64_t Value) { return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(Value) & 0xFFFFFFFFu)); }

std::string SignedHex(int64_t Value) {
    if (Value < 0) return "-" + Hex(static_cast<uint64_t>(-Value));
    return Hex(static_cast<uint64_t>(Value));
}

// ---- the executable image ---------------------------------------------------------------
Image::Image(const Bytes& Data) {
    if (Data.size() < ExeHeaderSize || std::string(Data.begin(), Data.begin() + 8) != std::string(ExeMagic, 8))
        throw LoadError("not a Citu executable (bad magic number)");
    uint32_t Version = GetU16(Data, 8);
    uint32_t SegmentCount = GetU16(Data, 10);
    Entry = GetU32(Data, 12);
    uint32_t Checksum = GetU32(Data, 16);
    Flags = GetU32(Data, 20);
    if (Version != ExeVersion) throw LoadError("unsupported executable version " + std::to_string(Version));
    if (Crc32(Data.data() + ExeHeaderSize, Data.size() - ExeHeaderSize) != Checksum)
        throw LoadError("checksum mismatch: the executable is damaged");
    size_t Position = ExeHeaderSize;
    for (uint32_t Index = 0; Index < SegmentCount; ++Index) {
        Segment Part;
        Part.Flags = GetU32(Data, Position);
        Part.Address = GetU32(Data, Position + 4);
        uint32_t FileSize = GetU32(Data, Position + 8);
        Part.MemorySize = GetU32(Data, Position + 12);
        Position += 16;
        Part.Data = Slice(Data, Position, FileSize);
        Position += FileSize;
        Segments.push_back(std::move(Part));
    }
    if (Position < Data.size()) {
        uint32_t Count = GetU32(Data, Position);
        Position += 4;
        for (uint32_t Index = 0; Index < Count; ++Index) {
            uint32_t Address = GetU32(Data, Position);
            uint32_t Length = GetU8(Data, Position + 4);
            Position += 5;
            Symbols.push_back({Address, ToText(Slice(Data, Position, Length))});
            Position += Length;
        }
        std::sort(Symbols.begin(), Symbols.end());
    }
}

std::string Image::Where(int64_t Pc) const {
    const std::pair<uint32_t, std::string>* Best = nullptr;
    for (const auto& Entry : Symbols)
        if (Entry.first <= Pc) Best = &Entry;
    if (Best) return Best->second + "+0x" + SignedHex(Pc - Best->first);
    return "0x" + SignedHex(Pc);
}

// ---- the machine ---------------------------------------------------------------------------
Machine::Machine(const Image& ProgramImage, ReadByte ReadFunction, WriteBytes WriteFunction, WriteBytes ErrorFunction)
    : Program(ProgramImage), Read(std::move(ReadFunction)), Write(std::move(WriteFunction)), Error(std::move(ErrorFunction)) {
    int64_t Top = 0;
    Low = INT64_MAX;
    for (const Segment& Part : Program.Segments) {
        Top = std::max<int64_t>(Top, static_cast<int64_t>(Part.Address) + Part.MemorySize);
        Low = std::min<int64_t>(Low, Part.Address);
    }
    if (Program.Segments.empty()) throw LoadError("the executable has no segments");
    Memory.assign(static_cast<size_t>(Top), 0);
    for (const Segment& Part : Program.Segments) {
        for (size_t Index = 0; Index < Part.Data.size() && Part.Address + Index < Memory.size(); ++Index)
            Memory[Part.Address + Index] = Part.Data[Index];
        int64_t End = static_cast<int64_t>(Part.Address) + Part.MemorySize;
        if (Part.Flags & FlagWrite) Writable.push_back({Part.Address, End});
        if (Part.Flags & FlagExecute) CodeRanges.push_back({Part.Address, End});
    }
}

// memory access with protection checks
void Machine::Check(int64_t Address, int64_t Count, bool Writing) const {
    if (Writing) {
        for (const auto& Range : Writable)
            if (Range.first <= Address && Address + Count <= Range.second) return;
        throw Fault("segmentation fault: write to read-only or unmapped address 0x" + SignedHex(Address));
    }
    if (Address < Low || Address + Count > static_cast<int64_t>(Memory.size()))
        throw Fault("segmentation fault: read from unmapped address 0x" + SignedHex(Address));
}

int32_t Machine::Load32(int64_t Address) const {
    Check(Address, 4, false);
    return GetI32(Memory, static_cast<size_t>(Address));
}

void Machine::Store32(int64_t Address, int64_t Value) {
    Check(Address, 4, true);
    SetU32(Memory, static_cast<size_t>(Address), static_cast<uint32_t>(Wrap32(Value)));
}

int64_t Machine::Binary(const std::string& Name, int64_t A, int64_t B) {
    if (Name == "DIV" || Name == "MOD") {
        if (B == 0) throw Fault("division by zero");
        int64_t Quotient = (std::llabs(A) / std::llabs(B)) * (((A < 0) == (B < 0)) ? 1 : -1);   // toward zero
        return Name == "DIV" ? Wrap32(Quotient) : Wrap32(A - B * Quotient);
    }
    if (Name == "ADD") return Wrap32(A + B);
    if (Name == "SUB") return Wrap32(A - B);
    if (Name == "MUL") return Wrap32(A * B);
    if (Name == "LT") return A < B;
    if (Name == "LE") return A <= B;
    if (Name == "GT") return A > B;
    if (Name == "GE") return A >= B;
    if (Name == "EQ") return A == B;
    return A != B;
}

int64_t Machine::Run(int64_t MaxSteps) {
    std::vector<int64_t> Stack, Calls;
    int64_t Pc = Program.Entry;
    auto Pop = [&]() -> int64_t {
        if (Stack.empty()) throw std::out_of_range("pop from empty list");
        int64_t Value = Stack.back();
        Stack.pop_back();
        return Value;
    };
    while (true) {
        Steps++;
        if (MaxSteps && Steps > MaxSteps) throw Fault("step limit reached (the program does not stop)");
        bool InCode = false;
        for (const auto& Range : CodeRanges)
            if (Range.first <= Pc && Pc < Range.second) InCode = true;
        if (!InCode) throw Fault("segmentation fault: jump to non-code address 0x" + SignedHex(Pc));
        uint8_t Op = Memory[static_cast<size_t>(Pc)];
        const OpcodeInfo* Info = FindOpcode(Op);
        if (!Info) throw Fault("illegal instruction 0x" + Hex(Op, 2) + " at " + Program.Where(Pc));
        const std::string& Name = Info->Name;
        int64_t At = Pc;
        int64_t Argument = 0;
        try {
            if (!Info->OperandKinds.empty() && Info->OperandKinds[0] != 'b')
                Argument = GetI32(Memory, static_cast<size_t>(Pc + 1));
        } catch (const std::out_of_range&) {
            throw Fault("instruction runs past the end of memory at " + Program.Where(At));
        }
        Pc += InstructionSize(Info->OperandKinds);
        try {
            if (Name == "PUSH") {
                Stack.push_back(Argument);
            } else if (Name == "LOAD") {
                Stack.push_back(Load32(Argument));
            } else if (Name == "STORE") {
                Store32(Argument, Pop());
            } else if (Name == "LOADB") {
                int64_t Address = Pop();
                Check(Address, 1, false);
                Stack.push_back(Memory[static_cast<size_t>(Address)]);
            } else if (Name == "STOREB") {
                int64_t Value = Pop(), Address = Pop();
                Check(Address, 1, true);
                Memory[static_cast<size_t>(Address)] = static_cast<uint8_t>(Value & 0xFF);
            } else if (Name == "DUP") {
                if (Stack.empty()) throw std::out_of_range("list index out of range");
                Stack.push_back(Stack.back());
            } else if (Name == "DROP") {
                Pop();
            } else if (Name == "SWAP") {
                if (Stack.size() < 2) throw std::out_of_range("list index out of range");
                std::swap(Stack[Stack.size() - 1], Stack[Stack.size() - 2]);
            } else if ((Op >= 0x10 && Op <= 0x14) || (Op >= 0x18 && Op <= 0x1D)) {
                int64_t B = Pop(), A = Pop();
                Stack.push_back(Binary(Name, A, B));
            } else if (Name == "NEG") {
                Stack.push_back(Wrap32(-Pop()));
            } else if (Name == "NOT") {
                Stack.push_back(Pop() == 0 ? 1 : 0);
            } else if (Name == "JMP") {
                Pc = Argument;
            } else if (Name == "JZ") {
                if (Pop() == 0) Pc = Argument;
            } else if (Name == "JNZ") {
                if (Pop() != 0) Pc = Argument;
            } else if (Name == "CALL") {
                if (Calls.size() >= 1024) throw Fault("call stack overflow");
                Calls.push_back(Pc);
                Pc = Argument;
            } else if (Name == "RET") {
                if (Calls.empty()) throw Fault("RET with an empty call stack");
                Pc = Calls.back();
                Calls.pop_back();
            } else if (Name == "ADDM") {
                Store32(Argument, static_cast<int64_t>(Load32(Argument)) + GetI32(Memory, static_cast<size_t>(At + 5)));
            } else if (Name == "SYS") {
                uint8_t Call = Memory[static_cast<size_t>(At + 1)];
                if (Call == 0) return Stack.empty() ? 0 : Pop();
                if (Call == 1) {
                    Write(std::string(1, static_cast<char>(Pop() & 0xFF)));
                } else if (Call == 2) {
                    Stack.push_back(Read());
                } else if (Call == 3) {
                    Error(std::string(1, static_cast<char>(Pop() & 0xFF)));
                } else {
                    throw Fault("unknown system call " + std::to_string(Call));
                }
            }
        } catch (const std::out_of_range&) {
            throw Fault("operand stack underflow at " + Program.Where(At));
        } catch (const Fault& Trap) {
            std::string Message = Trap.what();
            if (Message.find(" at ") == std::string::npos) throw Fault(Message + " (at " + Program.Where(At) + ")");
            throw;
        }
    }
}

RunResult RunBytes(const Bytes& Executable, const std::string& Input, int64_t MaxSteps) {
    RunResult Result;
    size_t Next = 0;
    Image Program(Executable);
    Machine Cpu(
        Program,
        [&]() -> int { return Next < Input.size() ? static_cast<unsigned char>(Input[Next++]) : -1; },
        [&](const std::string& Text) { Result.Output += Text; }, [&](const std::string& Text) { Result.ErrorText += Text; });
    try {
        Result.Status = Cpu.Run(MaxSteps);
    } catch (const Fault& Trap) {
        Result.ErrorText += std::string("runtime error: ") + Trap.what() + "\n";
        Result.Status = 1;
    }
    return Result;
}

}  // namespace Citu
