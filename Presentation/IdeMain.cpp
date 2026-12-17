// =============================================================================
// Presentation/IdeMain.cpp  -  the `citu-ide` command: the compiler environment in a browser
// =============================================================================
//   citu-ide [--port 8080]       then open http://localhost:8080
//
//   GET  /                        the page (Presentation/web/index.html, app.js, style.css)
//   GET  /api/workspace           the .citu files (left sidebar)
//   GET  /api/file?name=          one file's text
//   POST /api/file?name=          save (body = text)
//   POST /api/new?name=           new file from a template
//   POST /api/rename?from=&to=    rename
//   POST /api/delete?name=        delete
//   POST /api/run                 {"name", "source", "level", "input"} -> every phase's output
//   GET  /api/sources             the compiler's source folders (right sidebar)
//   GET  /api/source?path=        one compiler source file
//   GET  /api/language            Phase 1: grammar, keywords, operators, FIRST / FOLLOW sets
// =============================================================================
#include <iostream>

#include "../Phase 6 Code/Driver/Compiler.hpp"
#include "../Phase 1 Code/Language.hpp"
#include "../Phase 6 Code/Toolchain.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "ArtifactCollector.hpp"
#include "HttpServer.hpp"
#include "SourceBrowser.hpp"
#include "Workspace.hpp"

using namespace Citu;

namespace {

HttpResponse JsonReply(const Json& Data, int Status = 200) {
    HttpResponse Response;
    Response.Status = Status;
    Response.Body = Data.Dump(0);
    return Response;
}

HttpResponse ErrorReply(const std::string& Message, int Status = 400) {
    return JsonReply(Json::Object({{"error", Message}}), Status);
}

std::string QueryValue(const HttpRequest& Request, const std::string& Key) {
    auto Found = Request.Query.find(Key);
    if (Found == Request.Query.end()) throw std::runtime_error("missing parameter '" + Key + "'");
    return Found->second;
}

Json PairsToJson(const std::vector<std::pair<std::string, std::string>>& Pairs, const char* KeyName, const char* ValueName) {
    Json Out = Json::MakeArray();
    for (const auto& Entry : Pairs) Out.Push(Json::Object({{KeyName, Entry.first}, {ValueName, Entry.second}}));
    return Out;
}

// Phase 1: the language itself, and why the grammar is LL(1).
Json LanguageDescription() {
    Json Rules = Json::MakeArray();
    for (const GrammarRule& Rule : GrammarRules)
        Rules.Push(Json::Object({{"name", Rule.Name}, {"ebnf", Rule.Ebnf}, {"meaning", Rule.Meaning}}));
    Json Levels = Json::MakeArray();
    for (const BinaryLevel& Level : BinaryLevels) {
        Json Operators = Json::MakeArray();
        for (const auto& Operator : Level.Operators) Operators.Push(Operator.second);
        Levels.Push(Json::Object({{"rule", Level.Name}, {"operators", Operators}}));
    }
    const std::string ExpressionFirst = "!  -  INT_LIT  true  false  IDENT  (";
    Json First = Json::Array({
        Json::Object({{"symbol", "Program"}, {"first", "main"}, {"follow", "(none - followed by EOF)"}}),
        Json::Object({{"symbol", "Block"}, {"first", "{"}, {"follow", "EOF  magar  and FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "Statement"}, {"first", "int bool IDENT input print agar jab {"}, {"follow", "int bool IDENT input print agar jab { }"}}),
        Json::Object({{"symbol", "VarDecl"}, {"first", "int bool"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "AssignStmt / UpdateStmt"}, {"first", "IDENT (then meindalo | ++ | --)"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "InputStmt"}, {"first", "input"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "PrintStmt"}, {"first", "print"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "IfStmt"}, {"first", "agar"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "WhileStmt"}, {"first", "jab"}, {"follow", "FOLLOW(Statement)"}}),
        Json::Object({{"symbol", "Expression / OrExpr"}, {"first", ExpressionFirst}, {"follow", ")  ;"}}),
        Json::Object({{"symbol", "AndExpr"}, {"first", ExpressionFirst}, {"follow", "||  )  ;"}}),
        Json::Object({{"symbol", "EqExpr"}, {"first", ExpressionFirst}, {"follow", "&&  ||  )  ;"}}),
        Json::Object({{"symbol", "RelExpr"}, {"first", ExpressionFirst}, {"follow", "==  !=  &&  ||  )  ;"}}),
        Json::Object({{"symbol", "AddExpr"}, {"first", ExpressionFirst}, {"follow", "<  <=  >  >=  ==  !=  &&  ||  )  ;"}}),
        Json::Object({{"symbol", "MulExpr"}, {"first", ExpressionFirst}, {"follow", "+  -  <  <=  >  >=  ==  !=  &&  ||  )  ;"}}),
        Json::Object({{"symbol", "UnaryExpr / Primary"}, {"first", ExpressionFirst}, {"follow", "*  /  %  +  -  <  <=  >  >=  ==  !=  &&  ||  )  ;"}}),
    });
    return Json::Object({{"grammar_file", ReadFile(JoinPath(ProjectHome(), "Phase 1 Code/Grammar.ebnf"))},
                         {"rules", Rules},
                         {"keywords", PairsToJson(KeywordTable, "word", "kind")},
                         {"two_char_operators", PairsToJson(TwoCharOperatorTable, "text", "kind")},
                         {"one_char_operators", PairsToJson(OneCharOperatorTable, "text", "kind")},
                         {"token_kinds", PairsToJson(TokenDescriptionTable, "kind", "description")},
                         {"precedence", Levels},
                         {"first_follow", First}});
}

HttpResponse StaticFile(const std::string& Path) {
    std::string Name = Path == "/" ? "index.html" : Path.substr(1);
    if (Name != "index.html" && Name != "app.js" && Name != "style.css" && Name != "trees.js") return ErrorReply("not found", 404);
    HttpResponse Response;
    Response.Body = ReadFile(JoinPath(ProjectHome(), "Presentation/web/" + Name));
    Response.ContentType = EndsWith(Name, ".html") ? "text/html; charset=utf-8"
                           : EndsWith(Name, ".css") ? "text/css; charset=utf-8"
                                                    : "application/javascript; charset=utf-8";
    return Response;
}

}  // namespace

int main(int Count, char** Values) {
    CurrentProgramPath = Values[0];
    int Port = 8080;
    for (int Index = 1; Index + 1 < Count; ++Index)
        if (std::string(Values[Index]) == "--port") Port = std::atoi(Values[Index + 1]);

    Workspace Files(JoinPath(ProjectHome(), "Presentation/workspace"));
    Files.SeedExamples(JoinPath(ProjectHome(), "Presentation/examples"));
    SourceBrowser Sources(ProjectHome());
    const std::string BuildRoot = JoinPath(Files.FolderPath(), "build");

    auto Handle = [&](const HttpRequest& Request) -> HttpResponse {
        try {
            const std::string& Path = Request.Path;
            bool IsPost = Request.Method == "POST";
            if (!StartsWith(Path, "/api/")) return StaticFile(Path);
            if (Path == "/api/workspace") return JsonReply(Files.ListFiles());
            if (Path == "/api/file" && !IsPost) return JsonReply(Json::Object({{"name", QueryValue(Request, "name")},
                                                                               {"text", ValidUtf8(Files.ReadSource(QueryValue(Request, "name")))}}));
            if (Path == "/api/file" && IsPost) { Files.SaveSource(QueryValue(Request, "name"), Request.Body); return JsonReply(Json::Object({{"saved", true}})); }
            if (Path == "/api/new" && IsPost) { Files.CreateSource(QueryValue(Request, "name")); return JsonReply(Files.ListFiles()); }
            if (Path == "/api/rename" && IsPost) {
                Files.RenameSource(QueryValue(Request, "from"), QueryValue(Request, "to"));
                return JsonReply(Files.ListFiles());
            }
            if (Path == "/api/delete" && IsPost) { Files.DeleteSource(QueryValue(Request, "name")); return JsonReply(Files.ListFiles()); }
            if (Path == "/api/sources") return JsonReply(Sources.SourceTree());
            if (Path == "/api/source") return JsonReply(Json::Object({{"path", QueryValue(Request, "path")},
                                                                      {"text", ValidUtf8(Sources.ReadListedFile(QueryValue(Request, "path")))}}));
            if (Path == "/api/language") return JsonReply(LanguageDescription());
            if (Path == "/api/run" && IsPost) {
                Json Body = Json::Parse(Request.Body);
                RunRequest Run;
                Run.FileName = Body["name"].AsString();
                Files.PathOf(Run.FileName);                           // checks the name
                Run.SourceText = Body["source"].AsString();
                Run.Level = static_cast<int>(Body["level"].AsInt());
                if (Run.Level < 0 || Run.Level > 3) return ErrorReply("level must be 0..3");
                Run.InputText = Body.Has("input") ? Body["input"].AsString() : "";
                Run.BuildRoot = BuildRoot;
                Files.SaveSource(Run.FileName, Run.SourceText);
                return JsonReply(CollectArtifacts(Run));
            }
            return ErrorReply("unknown request " + Request.Method + " " + Path, 404);
        } catch (const std::exception& Problem) {
            return ErrorReply(ValidUtf8(Problem.what()));
        }
    };

    std::cout << "Citu IDE: open http://localhost:" << Port << "   (workspace: " << Files.FolderPath() << ")" << std::endl;
    if (!ServeHttp(Port, Handle)) {
        std::cerr << "citu-ide: cannot listen on port " << Port << " (is it already in use? try --port 8090)\n";
        return 1;
    }
    return 0;
}
