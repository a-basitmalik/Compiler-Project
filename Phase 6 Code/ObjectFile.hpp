// =============================================================================
// Phase 6 Code/ObjectFile.hpp  -  object files (.cobj) and static libraries (.clib)
// =============================================================================
// An object file is one assembled module that is not yet runnable: its
// addresses start at 0 in each section, it may use symbols other modules
// define, and it lists every place the linker still has to fill in.
//
// .cobj layout (little-endian)
//   header      magic "CITUOBJ\0", version u16, symbol count u16, relocation count u16,
//               string table size u32
//   sections    3 x (size u32, flags u32) for .text, .rodata, .bss; then the .text and
//               .rodata bytes (.bss has no bytes in the file: it is zero-filled when loaded)
//   symbols     name offset u32, value u32, section u8 (0 undefined, 1 .text, 2 .rodata,
//               3 .bss), binding u8 (0 local, 1 global)
//   relocations section u8, type u8 (1 = R_ABS32), symbol u16, offset u32, addend i32
//   strings     the symbol names, each ending in a 0 byte
//
// R_ABS32: write the final absolute address of symbol + addend into the 4 bytes
// at offset in section. Every address in CVM code is absolute, so this one
// relocation type is enough.
//
// .clib layout: magic "CITULIB\0", version u16, member count u16, an index
// (count u32, then name + member number u16 for every global symbol) and the
// members (name, size u32, the .cobj bytes). Names are a u8 length + UTF-8.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <vector>

#include "../Phase 1 Code/Shared/ByteIo.hpp"

namespace Citu {

enum SectionNumber : uint8_t { SectionUndefined = 0, SectionText = 1, SectionRodata = 2, SectionBss = 3 };
enum Binding : uint8_t { BindingLocal = 0, BindingGlobal = 1 };
constexpr uint8_t RelocationAbs32 = 1;
constexpr uint32_t ObjectVersion = 1;

std::string SectionName(int Section);          // "UND", ".text", ".rodata", ".bss"
uint32_t SectionFlags(int Section);            // R=1 W=2 X=4 NOBITS=8

struct ObjectSymbol {
    std::string Name;
    uint8_t Section = SectionUndefined;
    uint32_t Value = 0;                        // offset inside its section
    uint8_t Bind = BindingLocal;
    bool IsDefined() const { return Section != SectionUndefined; }
};

struct Relocation {
    uint8_t Section = SectionText;
    uint32_t Offset = 0;
    uint16_t Symbol = 0;                       // index into the symbol list
    int32_t Addend = 0;
    uint8_t Type = RelocationAbs32;
};

class ObjectFile {
public:
    explicit ObjectFile(std::string Name = "?") : Name(std::move(Name)) {}

    std::string Name;
    std::string MemberName;                    // set for library members ("print.cobj")
    Bytes Text, Rodata;
    uint32_t BssSize = 0;
    std::vector<ObjectSymbol> Symbols;
    std::vector<Relocation> Relocations;

    uint32_t SectionSize(int Section) const;
    const Bytes& SectionData(int Section) const;
    std::vector<std::string> DefinedGlobals() const;
    std::vector<std::string> UndefinedNames() const;

    Bytes ToBytes() const;
    static ObjectFile FromBytes(const Bytes& Data, const std::string& Name = "?");   // throws FormatError
};

class Library {
public:
    std::vector<ObjectFile> Members;
    std::map<std::string, size_t> Index() const;     // global symbol -> first member that defines it
    Bytes ToBytes() const;
    static Library FromBytes(const Bytes& Data, const std::string& Name = "?");
};

bool IsLibraryData(const Bytes& Data);
bool IsExecutableData(const Bytes& Data);

}  // namespace Citu
