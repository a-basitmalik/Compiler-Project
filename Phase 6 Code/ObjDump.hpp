// =============================================================================
// Phase 6 Code/ObjDump.hpp  -  show what is inside Citu binaries (like objdump / nm)
// =============================================================================
//   .cobj   sections, symbols, relocations, disassembled code
//   .clib   library index and every member
//   .cxe    segments, symbols and the linked code
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <vector>

#include "../Phase 1 Code/Shared/ByteIo.hpp"
#include "Cvm.hpp"
#include "ObjectFile.hpp"

namespace Citu {

// Lines "address: bytes  MNEMONIC operand" for CVM machine code.
std::vector<std::string> Disassemble(const Bytes& Code, uint32_t BaseAddress = 0,
                                     const std::map<uint32_t, std::string>& Labels = {},
                                     const std::map<uint32_t, std::string>& Relocations = {});

std::vector<std::string> DumpObject(const ObjectFile& Object);
std::vector<std::string> DumpLibrary(const Library& Archive, const std::string& Name);
std::vector<std::string> DumpExecutable(const Image& Program, const std::string& Name);

// Any of the three, chosen by the magic number.
std::vector<std::string> DumpBinary(const Bytes& Data, const std::string& Name);

}  // namespace Citu
