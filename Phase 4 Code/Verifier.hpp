// =============================================================================
// Phase 4 Code/Verifier.hpp  -  checks that generated code is well formed
// =============================================================================
// Every optimization pass in Phases 4 and 5 is followed by this check:
//   * every jump lands on a real instruction
//   * the stack never underflows
//   * every path reaches an instruction with the same stack depth
//   * the program ends with HALT at depth 0
// It returns the largest stack depth the program needs (max_stack).
//
// The stack-effect table also covers the citu-vm-v2 superinstructions that
// Optimizer 2 (Phase 5) adds.
// =============================================================================
#pragma once

#include <string>

#include "CodeGenerator.hpp"

namespace Citu {

// (values taken from the stack, values left on it); false when the op is unknown
bool StackEffect(const std::string& Op, int& Pops, int& Pushes);

// Throws CodegenError when the code is not well formed; returns max_stack.
int VerifyCode(const InstructionList& Code);

// A readable listing, one instruction per line (citu.py --show-ir).
std::string ListingText(const InstructionList& Code);

// Python str() of an instruction value: True / False for bools, digits for ints.
std::string ValueText(const Json& Value);

}  // namespace Citu
