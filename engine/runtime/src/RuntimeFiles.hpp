#pragma once

#include <optional>
#include <string_view>

// Files compiled into the runtime (the CMake build generates
// RuntimeFiles.generated.cpp with cmake/EmbedFiles.cmake).
namespace px::runtime::embedded {

struct WebFile {
    std::string_view content;
    const char* contentType;
};

// "blocked-words.txt".
[[nodiscard]] std::optional<WebFile> findRuntimeFile(std::string_view name);

} // namespace px::runtime::embedded
