// =============================================================================
// Phase 6 Code/ObjectFile.cpp
// =============================================================================
#include "ObjectFile.hpp"

#include "../Phase 1 Code/Shared/CituError.hpp"

namespace Citu {

static const std::string ObjectMagic("CITUOBJ\0", 8);
static const std::string LibraryMagic("CITULIB\0", 8);
static const std::string ExecutableMagic("CITUEXE\0", 8);

static bool HasMagic(const Bytes& Data, const std::string& Magic) {
    return Data.size() >= 8 && std::string(Data.begin(), Data.begin() + 8) == Magic;
}
bool IsLibraryData(const Bytes& Data) { return HasMagic(Data, LibraryMagic); }
bool IsExecutableData(const Bytes& Data) { return HasMagic(Data, ExecutableMagic); }

std::string SectionName(int Section) {
    switch (Section) {
        case SectionText: return ".text";
        case SectionRodata: return ".rodata";
        case SectionBss: return ".bss";
        default: return "UND";
    }
}

uint32_t SectionFlags(int Section) {
    if (Section == SectionText) return 1 | 4;
    if (Section == SectionRodata) return 1;
    return 1 | 2 | 8;
}

uint32_t ObjectFile::SectionSize(int Section) const {
    if (Section == SectionText) return static_cast<uint32_t>(Text.size());
    if (Section == SectionRodata) return static_cast<uint32_t>(Rodata.size());
    return BssSize;
}

const Bytes& ObjectFile::SectionData(int Section) const { return Section == SectionText ? Text : Rodata; }

std::vector<std::string> ObjectFile::DefinedGlobals() const {
    std::vector<std::string> Names;
    for (const ObjectSymbol& Entry : Symbols)
        if (Entry.Bind == BindingGlobal && Entry.IsDefined()) Names.push_back(Entry.Name);
    return Names;
}

std::vector<std::string> ObjectFile::UndefinedNames() const {
    std::vector<std::string> Names;
    for (const ObjectSymbol& Entry : Symbols)
        if (!Entry.IsDefined()) Names.push_back(Entry.Name);
    return Names;
}

// ---- binary form ---------------------------------------------------------------------------
Bytes ObjectFile::ToBytes() const {
    Bytes Strings;
    std::map<std::string, uint32_t> Offsets;
    for (const ObjectSymbol& Entry : Symbols) {
        if (Offsets.count(Entry.Name)) continue;
        Offsets[Entry.Name] = static_cast<uint32_t>(Strings.size());
        PutText(Strings, Entry.Name);
        PutU8(Strings, 0);
    }
    Bytes Out;
    PutText(Out, ObjectMagic);
    PutU16(Out, ObjectVersion);
    PutU16(Out, static_cast<uint32_t>(Symbols.size()));
    PutU16(Out, static_cast<uint32_t>(Relocations.size()));
    PutU32(Out, static_cast<uint32_t>(Strings.size()));
    for (int Section : {SectionText, SectionRodata, SectionBss}) {
        PutU32(Out, SectionSize(Section));
        PutU32(Out, SectionFlags(Section));
    }
    PutBytes(Out, Text);
    PutBytes(Out, Rodata);
    for (const ObjectSymbol& Entry : Symbols) {
        PutU32(Out, Offsets[Entry.Name]);
        PutU32(Out, Entry.Value);
        PutU8(Out, Entry.Section);
        PutU8(Out, Entry.Bind);
    }
    for (const Relocation& Fix : Relocations) {
        PutU8(Out, Fix.Section);
        PutU8(Out, Fix.Type);
        PutU16(Out, Fix.Symbol);
        PutU32(Out, Fix.Offset);
        PutI32(Out, Fix.Addend);
    }
    PutBytes(Out, Strings);
    return Out;
}

ObjectFile ObjectFile::FromBytes(const Bytes& Data, const std::string& Name) {
    if (!HasMagic(Data, ObjectMagic)) throw FormatError(Name + ": not a Citu object file");
    uint32_t Version = GetU16(Data, 8);
    uint32_t SymbolCount = GetU16(Data, 10), RelocationCount = GetU16(Data, 12), StringSize = GetU32(Data, 14);
    if (Version != ObjectVersion) throw FormatError(Name + ": unsupported object version " + std::to_string(Version));
    ObjectFile Object(Name);
    size_t Position = 18;
    uint32_t Sizes[3];
    for (uint32_t& Size : Sizes) {
        Size = GetU32(Data, Position);
        Position += 8;
    }
    Object.Text = Slice(Data, Position, Sizes[0]);
    Position += Sizes[0];
    Object.Rodata = Slice(Data, Position, Sizes[1]);
    Position += Sizes[1];
    Object.BssSize = Sizes[2];
    struct RawSymbol { uint32_t NameOffset, Value; uint8_t Section, Bind; };
    std::vector<RawSymbol> Raw;
    for (uint32_t Index = 0; Index < SymbolCount; ++Index) {
        Raw.push_back({GetU32(Data, Position), GetU32(Data, Position + 4), static_cast<uint8_t>(GetU8(Data, Position + 8)),
                       static_cast<uint8_t>(GetU8(Data, Position + 9))});
        Position += 10;
    }
    for (uint32_t Index = 0; Index < RelocationCount; ++Index) {
        Relocation Fix;
        Fix.Section = static_cast<uint8_t>(GetU8(Data, Position));
        Fix.Type = static_cast<uint8_t>(GetU8(Data, Position + 1));
        Fix.Symbol = static_cast<uint16_t>(GetU16(Data, Position + 2));
        Fix.Offset = GetU32(Data, Position + 4);
        Fix.Addend = GetI32(Data, Position + 8);
        Object.Relocations.push_back(Fix);
        Position += 12;
    }
    Bytes Strings = Slice(Data, Position, StringSize);
    for (const RawSymbol& Entry : Raw) {
        size_t End = Entry.NameOffset;
        while (End < Strings.size() && Strings[End] != 0) End++;
        if (End >= Strings.size()) throw FormatError(Name + ": bad string table");
        ObjectSymbol Symbol;
        Symbol.Name = std::string(Strings.begin() + Entry.NameOffset, Strings.begin() + static_cast<long>(End));
        Symbol.Section = Entry.Section;
        Symbol.Value = Entry.Value;
        Symbol.Bind = Entry.Bind;
        Object.Symbols.push_back(Symbol);
    }
    return Object;
}

// ---- libraries ---------------------------------------------------------------------------
static void PutName(Bytes& Out, const std::string& Name) {
    PutU8(Out, static_cast<uint32_t>(Name.size()));
    PutText(Out, Name);
}

static std::string ReadName(const Bytes& Data, size_t& Position) {
    uint32_t Length = GetU8(Data, Position);
    std::string Name = ToText(Slice(Data, Position + 1, Length));
    Position += 1 + Length;
    return Name;
}

std::map<std::string, size_t> Library::Index() const {
    std::map<std::string, size_t> Found;
    for (size_t Index = 0; Index < Members.size(); ++Index)
        for (const std::string& Name : Members[Index].DefinedGlobals()) Found.emplace(Name, Index);   // first one wins
    return Found;
}

Bytes Library::ToBytes() const {
    Bytes Out;
    PutText(Out, LibraryMagic);
    PutU16(Out, ObjectVersion);
    PutU16(Out, static_cast<uint32_t>(Members.size()));
    std::map<std::string, size_t> Found = Index();
    PutU32(Out, static_cast<uint32_t>(Found.size()));
    for (const auto& Entry : Found) {                 // sorted by name
        PutName(Out, Entry.first);
        PutU16(Out, static_cast<uint32_t>(Entry.second));
    }
    for (const ObjectFile& Member : Members) {
        Bytes Body = Member.ToBytes();
        PutName(Out, Member.MemberName.empty() ? Member.Name : Member.MemberName);
        PutU32(Out, static_cast<uint32_t>(Body.size()));
        PutBytes(Out, Body);
    }
    return Out;
}

Library Library::FromBytes(const Bytes& Data, const std::string& Name) {
    if (!HasMagic(Data, LibraryMagic)) throw FormatError(Name + ": not a Citu library");
    uint32_t Version = GetU16(Data, 8), Count = GetU16(Data, 10);
    if (Version != ObjectVersion) throw FormatError(Name + ": unsupported library version " + std::to_string(Version));
    size_t Position = 12;
    uint32_t IndexCount = GetU32(Data, Position);
    Position += 4;
    for (uint32_t Index = 0; Index < IndexCount; ++Index) {     // the index is rebuilt from the members
        ReadName(Data, Position);
        Position += 2;
    }
    Library Out;
    for (uint32_t Index = 0; Index < Count; ++Index) {
        std::string MemberName = ReadName(Data, Position);
        uint32_t Size = GetU32(Data, Position);
        Position += 4;
        Out.Members.push_back(ObjectFile::FromBytes(Slice(Data, Position, Size), Name + "(" + MemberName + ")"));
        Out.Members.back().MemberName = MemberName;
        Position += Size;
    }
    return Out;
}

}  // namespace Citu
