#pragma once

#include <optional>
#include <string_view>

// The avatar art and catalog, compiled in (the CMake build generates
// AvatarFiles.generated.cpp from engine/avatar/data with cmake/EmbedFiles.cmake).
namespace px::avatar::embedded {

struct WebFile {
    std::string_view content;
    const char* contentType;
};

// "atlas.png", "catalog.json".
[[nodiscard]] std::optional<WebFile> findAvatarFile(std::string_view name);

} // namespace px::avatar::embedded
