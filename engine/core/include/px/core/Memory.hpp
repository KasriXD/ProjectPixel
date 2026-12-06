#pragma once

#include <cstdint>

// How much memory this program uses (docs/performance.md#memory), for the
// performance report and the budget checks on phones.
namespace px {

struct ProcessMemory {
    std::uint64_t resident = 0; // bytes in memory now (0: unknown here)
    std::uint64_t peak = 0;     // the most so far (0: unknown here)
};

[[nodiscard]] ProcessMemory processMemory();

} // namespace px
