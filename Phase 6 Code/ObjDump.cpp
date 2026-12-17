// =============================================================================
// Phase 6 Code/ObjDump.cpp
// =============================================================================
#include "ObjDump.hpp"

#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace Citu {

static std::string SignedAddend(int32_t Addend) { return (Addend >= 0 ? "+" : "") + std::to_string(Addend); }

std::vector<std::string> Disassemble(const Bytes& Code, uint32_t BaseAddress, const std::map<uint32_t, std::string>& Labels,
                                     const std::map<uint32_t, std::string>& Relocations) {
    std::vector<std::string> Out;
    size_t Pc = 0;
    while (Pc < Code.size()) {
        uint8_t Op = Code[Pc];
        const OpcodeInfo* Info = FindOpcode(Op);
        uint32_t Address = BaseAddress + static_cast<uint32_t>(Pc);
        if (!Info) {
            Out.push_back("  " + Hex(Address, 6) + ":  " + Hex(Op, 2) + std::string(26, ' ') + ".byte 0x" + Hex(Op, 2));
            Pc += 1;
            continue;
        }
        size_t Size = static_cast<size_t>(InstructionSize(Info->OperandKinds));
        auto Label = Labels.find(Address);
        if (Label != Labels.end()) Out.push_back(Label->second + ":");
        std::vector<std::string> Arguments;
        size_t At = Pc + 1;
        for (char Kind : Info->OperandKinds) {
            if (Kind == 'b') {
                Arguments.push_back(std::to_string(GetU8(Code, At)));
                At += 1;
                continue;
            }
            int32_t Value = GetI32(Code, At);
            uint32_t Unsigned = static_cast<uint32_t>(Value);
            auto Fix = Relocations.find(static_cast<uint32_t>(At));
            auto Target = Labels.find(Unsigned);
            if (Fix != Relocations.end()) Arguments.push_back(std::to_string(Value) + "  <- " + Fix->second);
            else if (Kind == 'a' && Target != Labels.end()) Arguments.push_back("0x" + Hex(Unsigned) + " <" + Target->second + ">");
            else Arguments.push_back(Kind == 'a' ? "0x" + Hex(Unsigned) : std::to_string(Value));
            At += 4;
        }
        std::vector<std::string> Raw;
        for (size_t Index = Pc; Index < Pc + Size && Index < Code.size(); ++Index) Raw.push_back(Hex(Code[Index], 2));
        Out.push_back(RightStrip("  " + Hex(Address, 6) + ":  " + PadRight(Join(Raw, " "), 28) + PadRight(Info->Name, 7) + " " +
                                 Join(Arguments, ", ")));
        Pc += Size;
    }
    return Out;
}

std::vector<std::string> DumpObject(const ObjectFile& Object) {
    std::vector<std::string> Out = {Object.Name + ": Citu object file", "", "Sections:"};
    for (int Section : {SectionText, SectionRodata, SectionBss})
        Out.push_back("  " + PadRight(SectionName(Section), 8) + " size " + PadLeft(std::to_string(Object.SectionSize(Section)), 5));
    Out.insert(Out.end(), {"", "Symbols:", "  " + PadLeft("value", 8) + "  " + PadRight("section", 8) + " " + PadRight("bind", 7) + " name"});
    for (const ObjectSymbol& Symbol : Object.Symbols)
        Out.push_back("  " + Hex(Symbol.Value, 8) + "  " + PadRight(SectionName(Symbol.Section), 8) + " " +
                      PadRight(Symbol.Bind ? "GLOBAL" : "local", 7) + " " + Symbol.Name);
    Out.insert(Out.end(), {"", "Relocations:", "  " + PadLeft("offset", 8) + "  " + PadRight("section", 8) + " type     symbol"});
    for (const Relocation& Fix : Object.Relocations)
        Out.push_back("  " + Hex(Fix.Offset, 8) + "  " + PadRight(SectionName(Fix.Section), 8) + " R_ABS32  " +
                      Object.Symbols.at(Fix.Symbol).Name + (Fix.Addend ? " " + SignedAddend(Fix.Addend) : ""));
    std::map<uint32_t, std::string> Labels, Fixes;
    for (const ObjectSymbol& Symbol : Object.Symbols)
        if (Symbol.Section == SectionText) Labels[Symbol.Value] = Symbol.Name;           // the last one wins
    for (const Relocation& Fix : Object.Relocations)
        if (Fix.Section == SectionText)
            Fixes[Fix.Offset] = Object.Symbols.at(Fix.Symbol).Name + (Fix.Addend ? SignedAddend(Fix.Addend) : "");
    Out.push_back("");
    Out.push_back("Disassembly of .text (addresses start at 0 until the module is linked):");
    for (std::string& Line : Disassemble(Object.Text, 0, Labels, Fixes)) Out.push_back(std::move(Line));
    return Out;
}

std::vector<std::string> DumpLibrary(const Library& Archive, const std::string& Name) {
    std::vector<std::string> Out = {Name + ": Citu static library, " + std::to_string(Archive.Members.size()) + " members", "",
                                    "Index (symbol -> member):"};
    for (const auto& Entry : Archive.Index()) {
        const ObjectFile& Member = Archive.Members[Entry.second];
        Out.push_back("  " + PadRight(Entry.first, 22) + " " + (Member.MemberName.empty() ? Member.Name : Member.MemberName));
    }
    for (const ObjectFile& Member : Archive.Members) {
        Out.push_back("");
        Out.push_back(std::string(60, '-'));
        for (std::string& Line : DumpObject(Member)) Out.push_back(std::move(Line));
    }
    return Out;
}

std::vector<std::string> DumpExecutable(const Image& Program, const std::string& Name) {
    std::vector<std::string> Out = {Name + ": Citu executable, entry 0x" + Hex(Program.Entry), "", "Segments:"};
    for (const Segment& Part : Program.Segments) {
        std::string Flags;
        if (Part.Flags & 1) Flags += "R";
        if (Part.Flags & 2) Flags += "W";
        if (Part.Flags & 4) Flags += "X";
        Out.push_back("  0x" + Hex(Part.Address, 6) + "-0x" + Hex(static_cast<uint64_t>(Part.Address) + Part.MemorySize, 6) + "  " +
                      PadRight(Flags, 3) + " file " + PadLeft(std::to_string(Part.Data.size()), 5) + " memory " +
                      PadLeft(std::to_string(Part.MemorySize), 5));
    }
    Out.push_back("");
    Out.push_back(Program.Symbols.empty() ? "Symbols: none (stripped)" : "Symbols:");
    std::map<uint32_t, std::string> Labels;
    for (const auto& Entry : Program.Symbols) {
        Out.push_back("  0x" + Hex(Entry.first, 6) + "  " + Entry.second);
        Labels[Entry.first] = Entry.second;
    }
    Out.push_back("");
    Out.push_back("Disassembly of the code segment:");
    if (!Program.Segments.empty())
        for (std::string& Line : Disassemble(Program.Segments[0].Data, Program.Segments[0].Address, Labels)) Out.push_back(std::move(Line));
    return Out;
}

std::vector<std::string> DumpBinary(const Bytes& Data, const std::string& Name) {
    if (IsLibraryData(Data)) return DumpLibrary(Library::FromBytes(Data, Name), Name);
    if (IsExecutableData(Data)) return DumpExecutable(Image(Data), Name);
    return DumpObject(ObjectFile::FromBytes(Data, Name));
}

}  // namespace Citu
