// =============================================================================
// Phase 5 Code/ControlFlowGraph.hpp  -  basic blocks and the control-flow graph
// =============================================================================
// Optimizer 1, step 1. A basic block is a straight run of instructions that
// is only entered at its first instruction and only left at its last one.
// A new block (a "leader") starts at:
//   * pc 0
//   * every jump target
//   * the instruction after a jump or after HALT
// The successors of a block are the target of its last jump and, unless the
// last instruction is JUMP or HALT, the block right after it.
// =============================================================================
#pragma once

#include <vector>

#include "../Phase 4 Code/CodeGenerator.hpp"

namespace Citu {

struct BasicBlock {
    int64_t FirstPc = 0;
    int64_t LastPc = 0;
};

struct ControlFlowGraph {
    std::vector<BasicBlock> Blocks;
    std::vector<std::vector<size_t>> Successors;     // block index -> block indexes
    std::vector<std::vector<size_t>> Predecessors;

    Json ToJson(const InstructionList& Code) const;  // for the IDE's CFG view
};

ControlFlowGraph BuildControlFlowGraph(const InstructionList& Code);

}  // namespace Citu
