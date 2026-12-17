// =============================================================================
// Phase 1 Code/Language.cpp  -  the tables that define Citu's words and grammar
// =============================================================================
#include "Language.hpp"

namespace Citu {

const std::vector<std::pair<std::string, std::string>> KeywordTable = {
    {"main", "MAIN"}, {"agar", "AGAR"}, {"magar", "MAGAR"}, {"jab", "JAB"}, {"tak", "TAK"},
    {"int", "INT"}, {"bool", "BOOL"}, {"input", "INPUT"}, {"print", "PRINT"},
    {"true", "TRUE"}, {"false", "FALSE"},
    {"meindalo", "ASSIGN"},                 // x meindalo 5;  (assignment)
};

const std::vector<std::pair<std::string, std::string>> TwoCharOperatorTable = {
    {"==", "EQ"}, {"!=", "NE"}, {"<=", "LE"}, {">=", "GE"},
    {"&&", "AND"}, {"||", "OR"}, {"++", "INC"}, {"--", "DEC"},
};

const std::vector<std::pair<std::string, std::string>> OneCharOperatorTable = {
    {"+", "PLUS"}, {"-", "MINUS"}, {"*", "STAR"}, {"/", "SLASH"}, {"%", "PERCENT"},
    {"<", "LT"}, {">", "GT"}, {"!", "NOT"},
    {"(", "LPAREN"}, {")", "RPAREN"}, {"{", "LBRACE"}, {"}", "RBRACE"}, {";", "SEMI"},
};

const std::vector<std::pair<char32_t, char32_t>> EscapeTable = {
    {U'n', U'\n'}, {U't', U'\t'}, {U'"', U'"'}, {U'\\', U'\\'},
};

const std::vector<BinaryLevel> BinaryLevels = {
    {"OR", {{"OR", "||"}}},
    {"AND", {{"AND", "&&"}}},
    {"EQ", {{"EQ", "=="}, {"NE", "!="}}},
    {"REL", {{"LT", "<"}, {"LE", "<="}, {"GT", ">"}, {"GE", ">="}}},
    {"ADD", {{"PLUS", "+"}, {"MINUS", "-"}}},
    {"MUL", {{"STAR", "*"}, {"SLASH", "/"}, {"PERCENT", "%"}}},
};

const std::vector<std::pair<std::string, std::string>> TypeKeywordTable = {{"INT", "int"}, {"BOOL", "bool"}};

const std::vector<std::pair<std::string, std::string>> TokenDescriptionTable = {
    {"LPAREN", "'('"}, {"RPAREN", "')'"}, {"LBRACE", "'{'"}, {"RBRACE", "'}'"},
    {"SEMI", "';'"}, {"IDENT", "a variable name"}, {"EOF", "end of file"},
    {"MAIN", "'main'"}, {"TAK", "'tak'"}, {"ASSIGN", "'meindalo'"},
};

const std::vector<GrammarRule> GrammarRules = {
    {"Program", "Program = \"main\" \"(\" \")\" Block EOF", "the whole program: main() and one block"},
    {"Block", "Block = \"{\" { Statement } \"}\"", "braces around zero or more statements; a new scope"},
    {"Statement", "Statement = VarDecl | AssignStmt | InputStmt | PrintStmt | IfStmt | WhileStmt | UpdateStmt | Block",
     "one of eight kinds of statement"},
    {"VarDecl", "VarDecl = Type Identifier [ \"meindalo\" Expression ] \";\"", "declare a variable, with an optional first value"},
    {"Type", "Type = \"int\" | \"bool\"", "the two types"},
    {"AssignStmt", "AssignStmt = Identifier \"meindalo\" Expression \";\"", "give a variable a new value"},
    {"InputStmt", "InputStmt = \"input\" \"(\" Identifier \")\" \";\"", "read a value into a variable"},
    {"PrintStmt", "PrintStmt = \"print\" \"(\" ( StringLiteral | Expression ) \")\" \";\"", "print text or a value"},
    {"IfStmt", "IfStmt = \"agar\" \"(\" Expression \")\" Block [ \"magar\" Block ]", "if, with an optional else"},
    {"WhileStmt", "WhileStmt = \"jab\" \"tak\" \"(\" Expression \")\" Block", "loop while the condition is true"},
    {"UpdateStmt", "UpdateStmt = Identifier ( \"++\" | \"--\" ) \";\"", "add or subtract one"},
    {"Expression", "Expression = OrExpr", "an expression starts at the loosest level"},
    {"OrExpr", "OrExpr = AndExpr { \"||\" AndExpr }", "logical or (short-circuit)"},
    {"AndExpr", "AndExpr = EqExpr { \"&&\" EqExpr }", "logical and (short-circuit)"},
    {"EqExpr", "EqExpr = RelExpr { ( \"==\" | \"!=\" ) RelExpr }", "equality"},
    {"RelExpr", "RelExpr = AddExpr { ( \"<\" | \"<=\" | \">\" | \">=\" ) AddExpr }", "comparison"},
    {"AddExpr", "AddExpr = MulExpr { ( \"+\" | \"-\" ) MulExpr }", "addition and subtraction"},
    {"MulExpr", "MulExpr = UnaryExpr { ( \"*\" | \"/\" | \"%\" ) UnaryExpr }", "multiplication, division, remainder"},
    {"UnaryExpr", "UnaryExpr = ( \"!\" | \"-\" ) UnaryExpr | Primary", "not and minus"},
    {"Primary", "Primary = Integer | \"true\" | \"false\" | Identifier | \"(\" Expression \")\"", "a value or a bracket"},
};

namespace {
std::string LookupIn(const std::vector<std::pair<std::string, std::string>>& Table, const std::string& Key) {
    for (const auto& Entry : Table)
        if (Entry.first == Key) return Entry.second;
    return "";
}
}  // namespace

std::string LookupKeyword(const std::string& Word) { return LookupIn(KeywordTable, Word); }
std::string LookupTwoCharOperator(const std::string& Text) { return LookupIn(TwoCharOperatorTable, Text); }
std::string LookupOneCharOperator(const std::string& Text) { return LookupIn(OneCharOperatorTable, Text); }
std::string LookupTypeKeyword(const std::string& Kind) { return LookupIn(TypeKeywordTable, Kind); }

std::string DescribeTokenKind(const std::string& Kind) {
    std::string Description = LookupIn(TokenDescriptionTable, Kind);
    return Description.empty() ? Kind : Description;
}

}  // namespace Citu
