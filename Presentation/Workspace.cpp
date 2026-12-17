// =============================================================================
// Presentation/Workspace.cpp
// =============================================================================
#include "Workspace.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "../Phase 1 Code/Shared/TextUtils.hpp"

namespace fs = std::filesystem;

namespace Citu {

bool IsValidSourceName(const std::string& Name) {
    if (Name.size() < 6 || Name.size() > 80 || !EndsWith(Name, ".citu") || Name[0] == '.') return false;
    for (char C : Name)
        if (!(std::isalnum(static_cast<unsigned char>(C)) || C == '_' || C == '-' || C == '.' || C == ' ')) return false;
    return Name.find("..") == std::string::npos;
}

Workspace::Workspace(std::string FolderPath) : Folder(std::move(FolderPath)) { MakeDirectories(Folder); }

std::string Workspace::PathOf(const std::string& Name) const {
    if (!IsValidSourceName(Name))
        throw std::runtime_error("'" + Name + "' is not a valid file name (letters, digits, _ - . and spaces, ending in .citu)");
    return JoinPath(Folder, Name);
}

Json Workspace::ListFiles() const {
    std::vector<std::string> Names;
    for (const auto& Entry : fs::directory_iterator(Folder))
        if (Entry.is_regular_file() && IsValidSourceName(Entry.path().filename().string()))
            Names.push_back(Entry.path().filename().string());
    std::sort(Names.begin(), Names.end());
    Json Out = Json::MakeArray();
    for (const std::string& Name : Names)
        Out.Push(Json::Object({{"name", Name},
                               {"size", static_cast<int64_t>(fs::file_size(JoinPath(Folder, Name)))},
                               {"modified", static_cast<int64_t>(ModifiedTime(JoinPath(Folder, Name)))}}));
    return Out;
}

std::string Workspace::ReadSource(const std::string& Name) const { return ReadFile(PathOf(Name)); }

void Workspace::SaveSource(const std::string& Name, const std::string& Text) const { WriteFile(PathOf(Name), Text); }

void Workspace::CreateSource(const std::string& Name) const {
    std::string Path = PathOf(Name);
    if (FileExists(Path)) throw std::runtime_error(Name + " already exists");
    WriteFile(Path, "// " + Name + "\nmain()\n{\n    int x meindalo 5;\n    print(\"Hello from Citu\");\n    print(x * 2);\n}\n");
}

void Workspace::RenameSource(const std::string& From, const std::string& To) const {
    std::string Source = PathOf(From), Target = PathOf(To);
    if (!FileExists(Source)) throw std::runtime_error(From + " does not exist");
    if (FileExists(Target)) throw std::runtime_error(To + " already exists");
    fs::rename(Source, Target);
}

void Workspace::DeleteSource(const std::string& Name) const {
    std::string Path = PathOf(Name);
    if (!FileExists(Path)) throw std::runtime_error(Name + " does not exist");
    RemoveFile(Path);
}

void Workspace::SeedExamples(const std::string& ExamplesFolder) const {
    std::string Marker = JoinPath(Folder, ".seeded");
    if (FileExists(Marker) || !fs::is_directory(ExamplesFolder)) return;
    for (const auto& Entry : fs::directory_iterator(ExamplesFolder)) {
        std::string Name = Entry.path().filename().string();
        if (IsValidSourceName(Name) && !FileExists(JoinPath(Folder, Name))) fs::copy_file(Entry.path(), JoinPath(Folder, Name));
    }
    WriteFile(Marker, "examples copied from " + ExamplesFolder + "\n");
}

}  // namespace Citu
