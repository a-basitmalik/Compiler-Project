// =============================================================================
// Phase 6 Code/Linker.hpp  -  object files + static libraries -> executable (.cxe)
// =============================================================================
// Steps, as in a Unix static linker:
//  1. Input: every object file named is always linked. A library member is
//     only linked if it defines a symbol that is still undefined; this
//     repeats until nothing changes, so members may need each other
//     (input.cobj pulls in panic.cobj).
//  2. Symbol resolution: one table of global symbols. Two modules defining
//     the same global is an error ("multiple definition"), and so is a symbol
//     nobody defines ("undefined reference"). Local symbols stay private.
//  3. Layout: all .text sections one after another from 0x1000, then all
//     .rodata, then all .bss, each module aligned to 4 bytes and each segment
//     to 16. Page 0 stays unmapped, so a null address faults.
//  4. Relocation: every R_ABS32 field gets the final address of its symbol + addend.
//  5. Output: the executable (entry _start, three segments, a crc32 and,
//     unless stripped, the symbol table) and a link map.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "ObjectFile.hpp"

namespace Citu {

constexpr uint32_t LinkBase = 0x1000;

class Linker {
public:
    explicit Linker(std::string EntrySymbol = "_start") : Entry(std::move(EntrySymbol)) {}

    void AddObject(const ObjectFile& Object) { Objects.push_back(Object); }
    void AddLibrary(const Library& Archive, const std::string& Name = "library") { Libraries.push_back({Name, Archive}); }

    Bytes Link(bool Strip = false);                   // throws LinkError
    std::string MapText(const std::string& OutputName = "a.cxe") const;

    // ---- results, for the driver and the IDE
    std::string Entry;
    std::vector<ObjectFile> Objects;                  // in link order (library members appended)
    std::vector<std::tuple<std::string, std::string, std::string>> Why;   // (member, symbol, needed by)
    std::map<int, std::pair<uint32_t, uint32_t>> Segments;                // section -> (start, size)
    std::vector<std::pair<std::string, uint32_t>> Addresses;              // global name -> address, in definition order
    int Applied = 0;                                  // relocations applied

    uint32_t AddressOf(const std::string& Global) const;

private:
    void Resolve();
    void Layout();
    std::map<int, Bytes> Relocate();
    void Define(size_t ObjectIndex, std::map<std::string, size_t>& Defined) const;
    std::vector<std::pair<size_t, std::string>> AllUndefined(const std::map<std::string, size_t>& Defined) const;

    std::vector<std::pair<std::string, Library>> Libraries;
    std::map<std::string, size_t> DefinedBy;          // global -> object index
    std::map<std::pair<size_t, int>, uint32_t> Base;  // (object index, section) -> address
};

}  // namespace Citu
