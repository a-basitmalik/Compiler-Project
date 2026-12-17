// =============================================================================
// Phase 5 Code/OperandOrder.cpp
// =============================================================================
#include "OperandOrder.hpp"

#include <algorithm>
#include <map>

namespace Citu {

static const std::map<std::string, std::string> MirrorTable = {
    {"<", ">"}, {">", "<"}, {"<=", ">="}, {">=", "<="}, {"==", "=="}, {"!=", "!="}, {"+", "+"}, {"*", "*"}};

int StackNeed(const Json& Node) {
    const std::string& Kind = Node["kind"].AsString();
    if (Kind == "Unary") return StackNeed(Node["operand"]);
    if (Kind != "Binary") return 1;
    const std::string& Op = Node["op"].AsString();
    if (Op == "&&" || Op == "||")                  // compiled with jumps: one side at a time
        return std::max(StackNeed(Node["left"]), StackNeed(Node["right"]));
    return std::max(StackNeed(Node["left"]), StackNeed(Node["right"]) + 1);
}

Json OperandOrder::ReorderProgram(const Json& Program) {
    Json Copy = Program;
    Walk(Copy);
    return Copy;
}

void OperandOrder::Walk(Json& Node) {
    if (Node.IsArray()) {
        for (Json& Item : Node.Items()) Walk(Item);
        return;
    }
    if (!Node.IsObject()) return;
    for (const char* Key : {"body", "statements", "then", "otherwise", "condition", "value", "init", "operand", "left", "right"})
        if (Node.Has(Key) && !Node[Key].IsNull()) Walk(Node[Key]);
    const Json* Kind = Node.Find("kind");
    if (Kind && Kind->IsString() && Kind->AsString() == "Binary") {
        auto Mirror = MirrorTable.find(Node["op"].AsString());
        if (Mirror != MirrorTable.end() && StackNeed(Node["right"]) > StackNeed(Node["left"])) {
            Json Left = Node["left"];
            Node.Set("left", Node["right"]);
            Node.Set("right", Left);
            Node.Set("op", Mirror->second);
            Swapped++;
        }
    }
}

}  // namespace Citu
