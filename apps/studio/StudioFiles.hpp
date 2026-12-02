#pragma once

#include <optional>
#include <string_view>

// Files compiled into Studio (the CMake build generates StudioFiles.generated.cpp
// with cmake/EmbedFiles.cmake): the icons drawn by tools/studio_icons.py and the
// interface fonts (third_party/fonts).
namespace px::studio::embedded {

struct WebFile {
    std::string_view content;
    const char* contentType;
};

// "icons.png", "icons.txt", "Inter-Regular.ttf", "Inter-SemiBold.ttf", "JetBrainsMono-Regular.ttf".
[[nodiscard]] std::optional<WebFile> findStudioFile(std::string_view name);

} // namespace px::studio::embedded
