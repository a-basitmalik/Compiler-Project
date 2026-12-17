// =============================================================================
// Phase 2 Code/ParseTree.hpp  -  the concrete parse tree (derivation tree)
// =============================================================================
// While the parser builds the AST it can also record the full parse tree:
// one node for every grammar rule it entered (Program, Block, Statement,
// OrExpr, ..., Primary) and one leaf for every token it consumed. This is
// the tree a textbook draws for a derivation; the AST is the compact version
// that keeps only what later phases need. The IDE shows both.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "../Phase 1 Code/Shared/Json.hpp"
#include "Token.hpp"

namespace Citu {

class ParseTreeBuilder {
public:
    // Opens a rule node under the current one; CloseRule() returns to the parent.
    void OpenRule(const std::string& RuleName);
    void CloseRule();
    void AddToken(const Token& Consumed);
    bool Empty() const { return Nodes.empty(); }

    // {"rule": "Block", "children": [...]} and {"token": "IDENT", "text": "x", "line": 3, "column": 5}
    Json ToJson() const;
    int RuleCount() const;

    // Opens a rule for the lifetime of a C++ scope, so the tree stays
    // balanced even when a parse error unwinds through it.
    class RuleScope {
    public:
        RuleScope(ParseTreeBuilder* Builder, const std::string& RuleName) : Builder(Builder) {
            if (Builder) Builder->OpenRule(RuleName);
        }
        ~RuleScope() {
            if (Builder) Builder->CloseRule();
        }
        RuleScope(const RuleScope&) = delete;
        RuleScope& operator=(const RuleScope&) = delete;

    private:
        ParseTreeBuilder* Builder;
    };

private:
    struct Node {
        std::string Label;
        bool IsToken = false;
        Token Leaf;
        std::vector<size_t> Children;
    };
    Json NodeToJson(size_t Index) const;

    std::vector<Node> Nodes;
    std::vector<size_t> OpenStack;
};

}  // namespace Citu
