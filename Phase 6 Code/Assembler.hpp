// =============================================================================
// Phase 6 Code/Assembler.hpp  -  CVM assembly text (.casm) -> object file (.cobj)
// =============================================================================
// The same assembler builds the compiled program (from the Emitter) and the
// runtime library (Phase 6 Code/runtime/*.casm), like `as` does for both C output
// and libc.
//
// Syntax, one statement per line, ';' starts a comment:
//   label:                      a symbol for the current position (local unless .global)
//         .text / .rodata / .bss            switch section
//         .global name[, name]              export a symbol to other modules
//         .extern name[, name]              use a symbol another module defines
//         .asciz "text"                     the bytes of the text and a 0 byte
//         .byte n[, n] / .word n|sym        data (.rodata only)
//         .space n                          n zero bytes (.bss or .rodata)
//         .align n                          pad to a multiple of n
//         PUSH 5 / LOAD v_SY001 / ADDM count, -1 / SYS 1      instructions (see Cvm.hpp)
//
// An operand is a number (12, -3, 0x1F, 'A') or a symbol with an optional
// +/- offset. Every symbol operand becomes an R_ABS32 relocation, because its
// address is only known once the linker has placed all the modules.
//
// Two passes: pass 1 gives every label its section and offset, pass 2
// encodes the bytes and records the relocations.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <vector>

#include "ObjectFile.hpp"

namespace Citu {

class Assembler {
public:
    explicit Assembler(const std::string& ModuleName) : Object(ModuleName) {}
    ObjectFile Assemble(const std::string& Source);     // throws AssemblerError

private:
    struct Statement {
        int Line = 0;
        std::vector<std::string> Labels;
        std::string Op, Rest;
    };
    struct Operand {
        int64_t Value = 0;
        std::string Symbol;                  // empty for a plain number
    };

    std::vector<Statement> SplitStatements(const std::string& Source) const;
    ObjectSymbol& SymbolNamed(const std::string& Name);
    Operand ParseOperand(const std::string& Text, int Line) const;
    int64_t StatementSize(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line);
    int64_t EmitStatement(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line);
    int64_t EmitDirective(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line);
    void AddRelocation(int Section, int64_t Offset, const std::string& Name, int64_t Addend);
    static Bytes Pack(char Kind, int64_t Value, int Line);

    ObjectFile Object;
    std::map<std::string, size_t> SymbolIndex;         // name -> index in Object.Symbols
};

ObjectFile AssembleText(const std::string& Source, const std::string& ModuleName = "module");

// Helpers shared with the IDE's assembly view.
std::string StripAsmComment(const std::string& Line);
std::vector<std::string> SplitAsmOperands(const std::string& Text);
Bytes ParseAsmString(const std::string& Text, int Line);

}  // namespace Citu
