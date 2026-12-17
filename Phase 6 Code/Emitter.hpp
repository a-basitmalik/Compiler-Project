// =============================================================================
// Phase 6 Code/Emitter.hpp  -  instruction selection: verified IR -> CVM assembly
// =============================================================================
// The IR from Phases 4 and 5 is an abstract stack code where a variable is
// a name (SY001) and print / input are single instructions. The real
// machine (Cvm) only has memory addresses, 32-bit words and system calls:
//
//   IR                              CVM assembly
//   DECL x                          PUSH 0 / STORE v_x
//   INPUT x int|bool                CALL __citu_read_int|bool / STORE v_x
//   PUSH_INT n / PUSH_BOOL b        PUSH n / PUSH 1|0
//   LOAD x                          LOAD v_x
//   ADD ... NE, NEG, NOT, DUP       the same instruction
//   ADD_I c ... NE_I c              PUSH c / ADD ...            (CVM has no immediate forms)
//   PRINT int|bool                  CALL __citu_print_int|bool
//   PRINT_VAR x                     LOAD v_x / CALL __citu_print_...
//   PRINT_STR "text"                PUSH str_k / CALL __citu_print_str   (text in .rodata)
//   INC / DEC / ADD_TO x, n         ADDM v_x, +1 / -1 / n
//   JUMP t / JUMP_IF_FALSE t        JMP L_t / JZ L_t
//   JUMP_IF_TRUE t                  JNZ L_t
//   JUMP_UNLESS cmp t               cmp / JZ L_t
//   JUMP_UNLESS_I cmp c t           PUSH c / cmp / JZ L_t
//   HALT                            RET                          (back to crt0, which exits 0)
//
// Variables live in .bss (4 bytes each); identical strings share one
// .rodata entry. The print / input routines are external symbols that the
// linker takes from the runtime library (libcitu.clib).
// =============================================================================
#pragma once

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

// Variables: the "symbols" list of symbols.json ({"symbol_id", "name", ...}),
// used only to put each variable's name next to it as a comment.
std::string EmitAssembly(const InstructionList& Code, const std::string& SourceName, const Json& Variables);

// Text for an .asciz directive: printable ASCII as is, the rest as \xHH bytes.
std::string EscapeAsciz(const std::string& Text);

}  // namespace Citu
