// =============================================================================
// Presentation/ArtifactCollector.hpp  -  everything every phase produced, for one run
// =============================================================================
// When the Run button is pressed the IDE sends the source text here. The
// program goes through every phase, exactly as the citu command does, and
// the real output files are written to <workspace>/build/<name>/. On top of
// those files this collects what the views need:
//
//   phase2  tokens, the concrete parse tree (every rule the parser entered),
//           the AST straight from the parser
//   phase3  the annotated AST, symbols, scopes and the checker's decision log
//   phase4  -O0 and -O1 code with listings, max stack, the Phase 4 report
//   phase5  -O2 and -O3 code, the CFG with constant facts and liveness,
//           the optimizer reports
//   phase6  assembly, object file dump, runtime library, link map,
//           executable dump, and the program's output
//   files   every generated file with its size and content
//
// If a phase fails, the views of the earlier phases are still filled in and
// "error" says which phase stopped and where.
// =============================================================================
#pragma once

#include <string>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

struct RunRequest {
    std::string FileName = "program.citu";
    std::string SourceText;
    int Level = 3;
    std::string InputText;
    std::string BuildRoot;        // <workspace>/build
    int64_t MaxSteps = 5000000;   // stops endless loops
};

Json CollectArtifacts(const RunRequest& Request);

// Replace bytes that are not valid UTF-8, so the text can go into JSON.
std::string ValidUtf8(const std::string& Text);

}  // namespace Citu
