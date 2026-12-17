// =============================================================================
// Presentation/Workspace.hpp  -  the left sidebar: the user's .citu files
// =============================================================================
// Files live in Presentation/workspace. On the first start the programs in
// Presentation/examples are copied in.
// Names are checked so a request can never reach outside the folder.
// =============================================================================
#pragma once

#include <string>

#include "../Phase 1 Code/Shared/Json.hpp"

namespace Citu {

class Workspace {
public:
    explicit Workspace(std::string Folder);

    Json ListFiles() const;                                  // [{"name", "size", "modified"}]
    std::string ReadSource(const std::string& Name) const;
    void SaveSource(const std::string& Name, const std::string& Text) const;
    void CreateSource(const std::string& Name) const;        // with a small main() template
    void RenameSource(const std::string& From, const std::string& To) const;
    void DeleteSource(const std::string& Name) const;
    std::string PathOf(const std::string& Name) const;       // throws on a bad name
    const std::string& FolderPath() const { return Folder; }

    void SeedExamples(const std::string& ExamplesFolder) const;

private:
    std::string Folder;
};

// A file name the workspace accepts: letters, digits, _ - . and spaces, ending in .citu.
bool IsValidSourceName(const std::string& Name);

}  // namespace Citu
