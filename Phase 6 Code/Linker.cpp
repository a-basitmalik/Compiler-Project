// =============================================================================
// Phase 6 Code/Linker.cpp
// =============================================================================
#include "Linker.hpp"

#include <algorithm>
#include <set>

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "Cvm.hpp"

namespace Citu {

static uint32_t AlignUp(uint32_t Value, uint32_t Alignment) { return (Value + Alignment - 1) / Alignment * Alignment; }

static uint32_t SegmentFlags(int Section) {
    if (Section == SectionText) return FlagRead | FlagExecute;
    if (Section == SectionRodata) return FlagRead;
    return FlagRead | FlagWrite;
}

uint32_t Linker::AddressOf(const std::string& Global) const {
    for (const auto& Entry : Addresses)
        if (Entry.first == Global) return Entry.second;
    throw LinkError("no address for '" + Global + "'");
}

// ---- 1 + 2: choose the modules and resolve symbols -------------------------------------------
void Linker::Define(size_t ObjectIndex, std::map<std::string, size_t>& Defined) const {
    for (const std::string& Name : Objects[ObjectIndex].DefinedGlobals()) {
        auto Found = Defined.find(Name);
        if (Found != Defined.end())
            throw LinkError("multiple definition of '" + Name + "' (in " + Objects[Found->second].Name + " and " +
                            Objects[ObjectIndex].Name + ")");
        Defined[Name] = ObjectIndex;
    }
}

std::vector<std::pair<size_t, std::string>> Linker::AllUndefined(const std::map<std::string, size_t>& Defined) const {
    std::vector<std::pair<size_t, std::string>> Out;
    for (size_t Index = 0; Index < Objects.size(); ++Index)
        for (const std::string& Name : Objects[Index].UndefinedNames())
            if (!Defined.count(Name)) Out.push_back({Index, Name});
    return Out;
}

void Linker::Resolve() {
    std::map<std::string, size_t> Defined;
    for (size_t Index = 0; Index < Objects.size(); ++Index) Define(Index, Defined);
    std::set<std::pair<std::string, size_t>> Taken;
    bool Changed = true;
    while (Changed) {
        Changed = false;
        for (const auto& Missing : AllUndefined(Defined)) {
            for (const auto& Entry : Libraries) {
                std::map<std::string, size_t> Index = Entry.second.Index();
                auto Found = Index.find(Missing.second);
                if (Found == Index.end() || Taken.count({Entry.first, Found->second})) continue;
                Taken.insert({Entry.first, Found->second});
                std::string NeededBy = Objects[Missing.first].Name;
                Objects.push_back(Entry.second.Members[Found->second]);
                Define(Objects.size() - 1, Defined);
                Why.push_back({Objects.back().Name, Missing.second, NeededBy});
                Changed = true;
                break;
            }
            if (Changed) break;
        }
    }
    std::vector<std::pair<size_t, std::string>> Missing = AllUndefined(Defined);
    if (!Missing.empty())
        throw LinkError("undefined reference to '" + Missing[0].second + "' (used in " + Objects[Missing[0].first].Name + ")");
    if (!Defined.count(Entry)) throw LinkError("entry symbol '" + Entry + "' is not defined (is crt0 linked?)");
    DefinedBy = Defined;
}

// ---- 3: layout ----------------------------------------------------------------------------
void Linker::Layout() {
    Base.clear();
    Segments.clear();
    uint32_t Address = LinkBase;
    for (int Section : {SectionText, SectionRodata, SectionBss}) {
        Address = AlignUp(Address, 16);
        uint32_t Start = Address;
        for (size_t Index = 0; Index < Objects.size(); ++Index) {
            Address = AlignUp(Address, 4);
            Base[{Index, Section}] = Address;
            Address += Objects[Index].SectionSize(Section);
        }
        Segments[Section] = {Start, Address - Start};
    }
    Addresses.clear();
    for (size_t Index = 0; Index < Objects.size(); ++Index)
        for (const ObjectSymbol& Symbol : Objects[Index].Symbols)
            if (Symbol.IsDefined() && Symbol.Bind == BindingGlobal)
                Addresses.push_back({Symbol.Name, Base[{Index, Symbol.Section}] + Symbol.Value});
}

// ---- 4: relocation, building the segment images ------------------------------------------------
std::map<int, Bytes> Linker::Relocate() {
    std::map<int, Bytes> Images;
    Applied = 0;
    for (int Section : {SectionText, SectionRodata}) {
        Bytes& Image = Images[Section];
        Image.assign(Segments[Section].second, 0);
        for (size_t Index = 0; Index < Objects.size(); ++Index) {
            uint32_t At = Base[{Index, Section}] - Segments[Section].first;
            const Bytes& Data = Objects[Index].SectionData(Section);
            std::copy(Data.begin(), Data.end(), Image.begin() + At);
        }
    }
    for (size_t Index = 0; Index < Objects.size(); ++Index) {
        const ObjectFile& Object = Objects[Index];
        for (const Relocation& Fix : Object.Relocations) {
            if (Fix.Type != RelocationAbs32)
                throw LinkError(Object.Name + ": unknown relocation type " + std::to_string(Fix.Type));
            const ObjectSymbol& Symbol = Object.Symbols.at(Fix.Symbol);
            int64_t Value = (Symbol.IsDefined() ? Base[{Index, Symbol.Section}] + Symbol.Value : AddressOf(Symbol.Name)) +
                            static_cast<int64_t>(Fix.Addend);
            uint32_t Where = Base[{Index, Fix.Section}] - Segments[Fix.Section].first + Fix.Offset;
            SetU32(Images[Fix.Section], Where, static_cast<uint32_t>(Value & 0xFFFFFFFF));
            Applied++;
        }
    }
    return Images;
}

// ---- 5: the executable ----------------------------------------------------------------------
Bytes Linker::Link(bool Strip) {
    Resolve();
    Layout();
    std::map<int, Bytes> Images = Relocate();
    Bytes Body;
    for (int Section : {SectionText, SectionRodata, SectionBss}) {
        const Bytes& Data = Images[Section];
        PutU32(Body, SegmentFlags(Section));
        PutU32(Body, Segments[Section].first);
        PutU32(Body, static_cast<uint32_t>(Data.size()));
        PutU32(Body, Segments[Section].second);
        PutBytes(Body, Data);
    }
    if (!Strip) {
        std::vector<std::pair<uint32_t, std::string>> Sorted;
        for (const auto& Entry : Addresses) Sorted.push_back({Entry.second, Entry.first});
        std::sort(Sorted.begin(), Sorted.end());
        PutU32(Body, static_cast<uint32_t>(Sorted.size()));
        for (const auto& Entry : Sorted) {
            PutU32(Body, Entry.first);
            PutU8(Body, static_cast<uint32_t>(Entry.second.size()));
            PutText(Body, Entry.second);
        }
    }
    Bytes Out;
    PutText(Out, std::string(ExeMagic, 8));
    PutU16(Out, ExeVersion);
    PutU16(Out, 3);
    PutU32(Out, AddressOf(Entry));
    PutU32(Out, Crc32(Body.data(), Body.size()));
    PutU32(Out, 0);
    PutBytes(Out, Body);
    return Out;
}

std::string Linker::MapText(const std::string& OutputName) const {
    std::vector<std::string> Out = {"Link map for " + OutputName, "", "Modules (link order):"};
    for (const ObjectFile& Object : Objects) Out.push_back("  " + Object.Name);
    if (!Why.empty()) {
        Out.push_back("");
        Out.push_back("Library members pulled in:");
        for (const auto& Entry : Why)
            Out.push_back("  " + PadRight(std::get<0>(Entry), 34) + " for " + std::get<1>(Entry) + "  (needed by " +
                          std::get<2>(Entry) + ")");
    }
    Out.push_back("");
    Out.push_back("Memory map:");
    Out.push_back("  " + PadRight("segment", 9) + " " + PadLeft("start", 8) + " " + PadLeft("end", 8) + " " + PadLeft("size", 6) +
                  "  flags");
    for (int Section : {SectionText, SectionRodata, SectionBss}) {
        uint32_t Start = Segments.at(Section).first, Size = Segments.at(Section).second;
        std::string Flags;
        if (SegmentFlags(Section) & FlagRead) Flags += "R";
        if (SegmentFlags(Section) & FlagWrite) Flags += "W";
        if (SegmentFlags(Section) & FlagExecute) Flags += "X";
        Out.push_back("  " + PadRight(SectionName(Section), 9) + " 0x" + Hex(Start, 6) + " 0x" + Hex(Start + Size, 6) + " " +
                      PadLeft(std::to_string(Size), 6) + "  " + Flags);
        for (size_t Index = 0; Index < Objects.size(); ++Index)
            if (Objects[Index].SectionSize(Section))
                Out.push_back("      0x" + Hex(Base.at({Index, Section}), 6) + " " +
                              PadLeft(std::to_string(Objects[Index].SectionSize(Section)), 6) + "  " + Objects[Index].Name);
    }
    Out.push_back("");
    Out.push_back("Global symbols:");
    std::vector<std::pair<std::string, uint32_t>> ByAddress = Addresses;
    std::stable_sort(ByAddress.begin(), ByAddress.end(), [](const auto& A, const auto& B) { return A.second < B.second; });
    for (const auto& Entry : ByAddress)
        Out.push_back("  0x" + Hex(Entry.second, 6) + "  " + PadRight(Entry.first, 22) + " " + Objects[DefinedBy.at(Entry.first)].Name);
    Out.push_back("");
    Out.push_back("Entry point: " + Entry + " = 0x" + Hex(AddressOf(Entry), 6));
    Out.push_back("Relocations applied: " + std::to_string(Applied));
    return Join(Out, "\n") + "\n";
}

}  // namespace Citu
