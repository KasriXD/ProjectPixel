#pragma once

#include "px/online/PlatformClient.hpp"
#include "px/runtime/Store.hpp"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

// The store of a game server the platform started (docs/store.md): the
// platform charges purchases at the published price and keeps who has which
// pass. Scripts get answers at once from a copy in memory, fetched when a
// player arrives; purchases are sent on a worker thread and their outcomes
// come back on the next ticks.
namespace px::online {

class PlatformStore final : public runtime::IStore {
public:
    // `client` must carry the server key.
    explicit PlatformStore(PlatformClient client);
    ~PlatformStore() override;

    [[nodiscard]] bool owns(const std::string& account, const std::string& product) const override;
    void buy(std::uint32_t prompt, const std::string& account, const project::ProductDef& product) override;
    [[nodiscard]] std::vector<runtime::PurchaseOutcome> takeOutcomes() override;
    void prepare(const std::string& account) override;
    [[nodiscard]] bool ready(const std::string& account) const override;
    void playerJoined(const std::string& account) override;
    void playerLeft(const std::string& account) override;

    // Waits until queued work is done, at most `seconds` (tests, shutdown).
    void flush(double seconds);

private:
    void run();
    struct Job {
        enum class Kind { Passes, Buy } kind = Kind::Passes;
        std::uint32_t prompt = 0;
        std::string account;
        project::ProductDef product;
    };

    PlatformClient m_client;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::condition_variable m_idle;
    std::deque<Job> m_jobs;
    std::set<std::pair<std::string, std::string>> m_passes; // (account, product)
    std::set<std::string> m_players; // joined or about to
    std::set<std::string> m_ready;   // their passes are known (or could not be read)
    std::vector<runtime::PurchaseOutcome> m_outcomes;
    bool m_busy = false;
    bool m_stop = false;
    std::thread m_worker;
};

} // namespace px::online
