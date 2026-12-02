#include "px/runtime/Store.hpp"

namespace px::runtime {

bool MemoryStore::owns(const std::string& account, const std::string& product) const {
    std::lock_guard lock(m_mutex);
    return m_passes.contains({account, product});
}

void MemoryStore::buy(std::uint32_t prompt, const std::string& account, const project::ProductDef& product) {
    std::lock_guard lock(m_mutex);
    if (product.kind == project::ProductKind::Pass) m_passes.insert({account, product.id});
    ++m_purchases;
    m_outcomes.push_back({prompt, account, product.id, true, {}});
}

std::vector<PurchaseOutcome> MemoryStore::takeOutcomes() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_outcomes, {});
}

void MemoryStore::grant(const std::string& account, const std::string& product) {
    std::lock_guard lock(m_mutex);
    m_passes.insert({account, product});
}

std::size_t MemoryStore::purchases() const {
    std::lock_guard lock(m_mutex);
    return m_purchases;
}

} // namespace px::runtime
