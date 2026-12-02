#pragma once

#include "px/core/Result.hpp"
#include "px/editor/EditorProject.hpp"
#include "px/editor/Library.hpp"
#include "px/project/Template.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// Templates on Studio's start page (docs/templates.md): ready games to start
// from. A template copies a project folder (the examples) or builds a level
// from the starter library's objects into a new project.
namespace px::editor {

struct TemplateInfo {
    std::string id;                 // the file name without ".template.json"
    std::filesystem::path file;
    std::filesystem::path picture;  // "<id>.png" next to it (empty if there is none)
    std::filesystem::path copyFrom; // the folder a "copy" template copies (empty otherwise)
    project::TemplateManifest manifest;
};

// Every "*.template.json" in `folder`, in gallery order (then by name). Templates
// that cannot be read are left out and reported in `problems`; a "copy" template
// whose folder is missing too.
[[nodiscard]] std::vector<TemplateInfo> loadTemplates(const std::filesystem::path& folder,
                                                      std::vector<std::string>* problems = nullptr);

// Makes a new project named `name` in `folder` (which must not exist or be empty)
// from a template: copied, or built from `library`'s objects and saved.
[[nodiscard]] Result<std::unique_ptr<EditorProject>> createFromTemplate(const std::filesystem::path& folder,
                                                                        std::string name,
                                                                        const TemplateInfo& info,
                                                                        const Library& library);

// Builds a template's level into an open scene (what createFromTemplate does for
// a level template). The scene is changed as one undo step per object.
[[nodiscard]] Status buildTemplate(EditorProject& project, SceneDocument& document, const Library& library,
                                   const project::TemplateManifest& manifest);

} // namespace px::editor
