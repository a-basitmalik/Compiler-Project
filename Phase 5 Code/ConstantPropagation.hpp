// =============================================================================
// Phase 5 Code/ConstantPropagation.hpp  -  forward data-flow over the CFG
// =============================================================================
// Optimizer 1, step 2. A variable gets a value from DECL (0 / false), input(),
// ++ / -- and STORE (x meindalo ...). The analysis finds, at every point,
// which variables hold one known constant on every path, and replaces
// LOAD x by that constant:
//     int i; i++; i++; print(i * 10);      ->  print(20)
//     int k meindalo 6; print(k * 7);       ->  print(42)
// A STORE is known only when a constant is pushed right before it. A
// variable becomes "not a constant" (NAC) after input() and where paths
// with different values meet (for example at the top of a loop).
//
// Lattice per variable:   Missing (not declared on this path)
//                         a constant (int or bool)
//                         NotConstant (NAC)
// Meet:  c meet c = c,  c meet d = NAC,  x meet Missing = x
// =============================================================================
#pragma once

#include <map>
#include <string>

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

struct ConstantValue {
    enum class State { Missing, NotConstant, Bool, Int };
    State Kind = State::Missing;
    int64_t Value = 0;

    static ConstantValue NotConstant() { return {State::NotConstant, 0}; }
    static ConstantValue FromJson(const Json& Literal);
    bool IsKnown() const { return Kind == State::Bool || Kind == State::Int; }
    Json ToJson() const;                               // the constant as a Json value
    bool operator==(const ConstantValue& Other) const { return Kind == Other.Kind && Value == Other.Value; }
};

using VariableFacts = std::map<std::string, ConstantValue>;   // symbol ID -> what it holds

// One instruction's effect on the facts. Previous is the instruction just
// before it in the same basic block (nullptr at the start of a block).
void TransferInstruction(const Json& Instruction, VariableFacts& Facts, const Json* Previous);

// Replace every LOAD whose variable is a known constant. Stats gets
// constants_propagated. FactsAtBlockStart (optional) receives the result of
// the analysis, for the IDE.
InstructionList PropagateConstants(const InstructionList& Code, Json& Stats, Json* FactsAtBlockStart = nullptr);

}  // namespace Citu
