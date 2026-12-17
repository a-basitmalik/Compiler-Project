// =============================================================================
// Presentation/SourceBrowser.hpp  -  the right sidebar: the compiler's own source code
// =============================================================================
// Groups the C++ sources into one folder per phase (Phase 1 .. Phase 6), the
// shared code, the driver, the IDE itself and the tests, so it is easy to see
// where each part of the compiler is written. Only files in that list can be
// read through the IDE.
// =============================================================================
#pragma once

#include <string>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

class SourceBrowser {
public:
    explicit SourceBrowser(std::string ProjectFolder) : Root(std::move(ProjectFolder)) {}

    // [{"folder", "title", "summary", "files": [{"path", "name", "lines", "description"}]}]
    Json SourceTree() const;
    // The text of one listed file (path relative to the project folder).
    std::string ReadListedFile(const std::string& RelativePath) const;

private:
    std::string Root;
};

}  // namespace Citu
