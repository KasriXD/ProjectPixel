#include "px/project/Budgets.hpp"

#include "px/assets/Image.hpp"
#include "px/assets/Mipmaps.hpp"
#include "px/project/Project.hpp"

#include <algorithm>
#include <format>
#include <string_view>

namespace px::project {

bool BudgetReport::ok() const {
    return std::all_of(lines.begin(), lines.end(), [](const BudgetLine& l) { return l.ok(); });
}

std::string formatBytes(std::uint64_t bytes) {
    if (bytes >= (1ull << 20)) return std::format("{:.1f} MiB", static_cast<double>(bytes) / 1048576.0);
    if (bytes >= 1024) return std::format("{} KiB", (bytes + 512) / 1024);
    return std::format("{} bytes", bytes);
}

Result<BudgetReport> checkBudgets(const Package& full) {
    auto players = playerPackage(full);
    if (!players) return players.error();
    const Package& pkg = players.value();
    BudgetReport report;
    report.lines.push_back({"Download for players", encodePackage(pkg).size(), kDownloadBudget, "bytes"});

    const PackageFile* manifestFile = pkg.find("project.json");
    if (manifestFile == nullptr) return makeError(ErrorCode::InvalidArgument, "the package has no project.json");
    const std::string_view text(reinterpret_cast<const char*>(manifestFile->data.data()), manifestFile->data.size());
    auto manifest = parseProjectManifest(text, "project.json");
    if (!manifest) return manifest.error();
    std::uint64_t textureBytes = 0;
    int largestSide = 0;
    for (const auto& entry : manifest->assets.entries()) {
        if (entry.type != assets::AssetType::Texture) continue;
        const PackageFile* file = pkg.find(entry.path);
        if (file == nullptr) continue; // only on the server
        auto image = assets::decodeImage(file->data, entry.path);
        if (!image) return makeError(ErrorCode::InvalidArgument, "{}: {}", entry.path, image.error().message);
        // Smooth pictures also keep their smaller copies (mipmaps, docs/high-resolution.md#mipmaps).
        textureBytes +=
            assets::textureBytes({image->width, image->height}, entry.filter == assets::TextureFilter::Linear);
        const int side = std::max(image->width, image->height);
        if (side > largestSide) {
            largestSide = side;
            report.largestTexture = entry.name;
        }
    }
    report.lines.push_back({"Textures in memory", textureBytes, kTextureMemoryBudget, "bytes"});
    report.lines.push_back({"Largest texture side", static_cast<std::uint64_t>(largestSide),
                            static_cast<std::uint64_t>(kTextureSideBudget), "pixels"});
    for (const auto& f : pkg.files) report.largest.emplace_back(f.path, f.data.size());
    std::sort(report.largest.begin(), report.largest.end(),
              [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    if (report.largest.size() > 5) report.largest.resize(5);
    return report;
}

} // namespace px::project
