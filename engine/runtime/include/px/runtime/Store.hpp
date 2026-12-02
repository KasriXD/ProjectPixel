#pragma once

#include "px/project/Project.hpp"

#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// The store (docs/store.md): things a game sells for Pixels. Scripts ask
// (Store.prompt), the program running the game shows the question (the
// engine draws it, not the game), the player answers, and an IStore makes
// the purchase: on a platform's game server the platform charges the
// published price (online::PlatformStore); elsewhere (Studio, playing alone,
// tests) purchases are tests and nothing is charged (MemoryStore).
namespace px::runtime {

// How a purchase ended.
struct PurchaseOutcome {
    std::uint32_t prompt = 0; // the question it answers
    std::string account;
    std::string product;
    bool ok = false;
    std::string message; // why not, for the player (e.g. "You need 30 more Pixels")
};

class IStore {
public:
    virtual ~IStore() = default;
    // Whether the account has the pass (from what the store knows now).
    [[nodiscard]] virtual bool owns(const std::string& account, const std::string& product) const = 0;
    // The player said yes: buy it. The outcome comes from takeOutcomes(), now or later.
    virtual void buy(std::uint32_t prompt, const std::string& account, const project::ProductDef& product) = 0;
    [[nodiscard]] virtual std::vector<PurchaseOutcome> takeOutcomes() = 0;
    // A player is about to join (a game server calls this while their saved data loads):
    // a store that asks elsewhere fetches their passes, so Store.owns is right from
    // PlayerJoined on. ready() says when it has them (or gave up).
    virtual void prepare(const std::string& /*account*/) {}
    [[nodiscard]] virtual bool ready(const std::string& /*account*/) const { return true; }
    // Players arriving and leaving (a store that asks elsewhere fetches their passes).
    virtual void playerJoined(const std::string& /*account*/) {}
    virtual void playerLeft(const std::string& /*account*/) {}
    // Purchases are tests: nothing is charged (the question says so).
    [[nodiscard]] virtual bool test() const { return false; }
};

// In memory: every purchase works at once and costs nothing. Thread-safe.
class MemoryStore : public IStore {
public:
    [[nodiscard]] bool owns(const std::string& account, const std::string& product) const override;
    void buy(std::uint32_t prompt, const std::string& account, const project::ProductDef& product) override;
    [[nodiscard]] std::vector<PurchaseOutcome> takeOutcomes() override;
    [[nodiscard]] bool test() const override { return true; }
    // Gives an account a pass (tests; a store that learns from elsewhere).
    void grant(const std::string& account, const std::string& product);
    // How many purchases were made (tests).
    [[nodiscard]] std::size_t purchases() const;

private:
    mutable std::mutex m_mutex;
    std::set<std::pair<std::string, std::string>> m_passes; // (account, product)
    std::vector<PurchaseOutcome> m_outcomes;
    std::size_t m_purchases = 0;
};

} // namespace px::runtime
