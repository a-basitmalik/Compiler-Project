// =============================================================================
// Phase 2 Code/ParseTree.cpp
// =============================================================================
#include "ParseTree.hpp"

namespace Citu {

void ParseTreeBuilder::OpenRule(const std::string& RuleName) {
    Node NewNode;
    NewNode.Label = RuleName;
    size_t NewIndex = Nodes.size();
    Nodes.push_back(NewNode);
    if (!OpenStack.empty()) Nodes[OpenStack.back()].Children.push_back(NewIndex);
    OpenStack.push_back(NewIndex);
}

void ParseTreeBuilder::CloseRule() {
    if (!OpenStack.empty()) OpenStack.pop_back();
}

void ParseTreeBuilder::AddToken(const Token& Consumed) {
    Node Leaf;
    Leaf.Label = Consumed.Kind;
    Leaf.IsToken = true;
    Leaf.Leaf = Consumed;
    size_t LeafIndex = Nodes.size();
    Nodes.push_back(Leaf);
    if (!OpenStack.empty()) Nodes[OpenStack.back()].Children.push_back(LeafIndex);
}

Json ParseTreeBuilder::NodeToJson(size_t Index) const {
    const Node& Current = Nodes[Index];
    if (Current.IsToken) {
        return Json::Object({{"token", Current.Leaf.Kind},
                             {"text", Current.Leaf.Lexeme},
                             {"line", Current.Leaf.Line},
                             {"column", Current.Leaf.Column}});
    }
    Json Children = Json::MakeArray();
    for (size_t Child : Current.Children) Children.Push(NodeToJson(Child));
    return Json::Object({{"rule", Current.Label}, {"children", Children}});
}

Json ParseTreeBuilder::ToJson() const { return Nodes.empty() ? Json() : NodeToJson(0); }

int ParseTreeBuilder::RuleCount() const {
    int Count = 0;
    for (const Node& Current : Nodes)
        if (!Current.IsToken) ++Count;
    return Count;
}

}  // namespace Citu
