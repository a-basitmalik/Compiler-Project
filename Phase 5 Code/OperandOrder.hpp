// =============================================================================
// Phase 5 Code/OperandOrder.hpp  -  Optimizer 2, step 1: operand ordering (Ershov numbers)
// =============================================================================
// On a stack machine the deepest stack a binary expression needs is
//     need(a op b) = max(need(a), need(b) + 1)       need(leaf) = 1
// For + * == != and the comparisons (whose mirror image is used: a < b
// becomes b > a) the side that needs more stack is evaluated first, so the
// stack stays shallower (Sethi-Ullman ordering). && and || are never
// reordered (short-circuit order), and evaluating a Citu expression has no
// side effects, so the result is the same.
// =============================================================================
#pragma once

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

// Stack slots needed to evaluate Node (its Ershov number).
int StackNeed(const Json& Node);

class OperandOrder {
public:
    Json ReorderProgram(const Json& Program);     // a new copy; the input is unchanged
    int Swapped = 0;

private:
    void Walk(Json& Node);
};

}  // namespace Citu
