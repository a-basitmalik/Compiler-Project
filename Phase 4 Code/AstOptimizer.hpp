// =============================================================================
// Phase 4 Code/AstOptimizer.hpp  -  constant folding and identities on the AST
// =============================================================================
// Phase 4, part 2, pass 1 (runs before code generation).
//   - constant folding:      2 * 3 + 1 -> 7        !(4 > 5) -> true
//   - algebraic identities:  x + 0, x - 0, x * 1, x / 1, 0 + x, 1 * x -> x
//                            - - x, ! ! x -> x
//                            b == true -> b    b != false -> b
//                            b == false -> !b  b != true -> !b
//                            true && b, b && true, false || b, b || false -> b
//                            false && b -> false   true || b -> true
//   - constant conditions:   agar (true) A magar B -> A
//                            agar (false) A magar B -> B
//                            jab tak (false) A -> (nothing)
// A division or modulo is never folded when the divisor is 0, so the program
// still stops with "division by zero" when it runs.
// =============================================================================
#pragma once

#include <vector>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

class AstOptimizer {
public:
    // A new, optimized copy of the program; the input is not changed.
    Json OptimizeProgram(const Json& Program);

    // {"folded", "simplified", "branches_removed"}
    Json Stats = Json::Object({{"folded", 0}, {"simplified", 0}, {"branches_removed", 0}});

private:
    void OptimizeBlock(Json& Block);
    std::vector<Json> OptimizeStatement(Json Statement);   // the statements that replace it
    Json OptimizeExpression(Json Expression);
    Json Folded(const Json& Node, const Json& Value);
    Json Simplified(Json Node);
    void Count(const char* Key);
};

// A literal node in the place of Node, keeping its line and column.
Json MakeLiteral(const Json& Node, const Json& Value);

// Node is a Kind node (and, when Value is given, has that value).
bool IsKind(const Json& Node, const char* Kind);
bool IsLiteral(const Json& Node, const char* Kind, const Json& Value);

}  // namespace Citu
