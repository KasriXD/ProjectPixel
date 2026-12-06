#pragma once

#include "px/core/Result.hpp"
#include "px/project/Package.hpp"

#include <cstdint>
#include <string>
#include <vector>

// Budgets for games on cheap phones (docs/performance.md#budgets): how much
// players download and how much memory the game's pictures take. Checked by
// px-headless --budgets, Studio (Project Settings > Budgets) and CI.
namespace px::project {

inline constexpr std::uint64_t kDownloadBudget = 50ull << 20;      // the players' package: mobile data
inline constexpr std::uint64_t kTextureMemoryBudget = 96ull << 20; // every texture, 4 bytes a pixel
inline constexpr int kTextureSideBudget = 4096;                    // cheap phones' graphics chips go no larger

struct BudgetLine {
    std::string name;       // "Download for players"
    std::uint64_t value = 0;
    std::uint64_t budget = 0;
    std::string unit;       // "bytes" or "pixels"
    [[nodiscard]] bool ok() const { return value <= budget; }
};

struct BudgetReport {
    std::vector<BudgetLine> lines;
    // The largest files players download (path, bytes), largest first, at most 5.
    std::vector<std::pair<std::string, std::uint64_t>> largest;
    std::string largestTexture; // its name, for the side budget
    [[nodiscard]] bool ok() const;
};

// Checks a project's full package (collectPackage): the players' download
// (playerPackage, encoded), its textures' memory and their largest side.
[[nodiscard]] Result<BudgetReport> checkBudgets(const Package& full);
// "12.3 MiB", "820 KiB", "512 bytes".
[[nodiscard]] std::string formatBytes(std::uint64_t bytes);

} // namespace px::project
