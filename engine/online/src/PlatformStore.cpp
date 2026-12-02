#include "px/online/PlatformStore.hpp"

#include "px/core/Log.hpp"

#include <chrono>
#include <format>

namespace px::online {

PlatformStore::PlatformStore(PlatformClient client) : m_client(std::move(client)) {
    m_client.setTimeoutSeconds(15);
    m_worker = std::thread([this] { run(); });
}

PlatformStore::~PlatformStore() {
    flush(10.0);
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

bool PlatformStore::owns(const std::string& account, const std::string& product) const {
    std::lock_guard lock(m_mutex);
    return m_passes.contains({account, product});
}

void PlatformStore::buy(std::uint32_t prompt, const std::string& account, const project::ProductDef& product) {
    std::lock_guard lock(m_mutex);
    m_jobs.push_back(Job{Job::Kind::Buy, prompt, account, product});
    m_wake.notify_one();
}

std::vector<runtime::PurchaseOutcome> PlatformStore::takeOutcomes() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_outcomes, {});
}

void PlatformStore::prepare(const std::string& account) {
    std::lock_guard lock(m_mutex);
    if (!m_players.insert(account).second) return; // asked already
    m_jobs.push_back(Job{Job::Kind::Passes, 0, account, {}});
    m_wake.notify_one();
}

bool PlatformStore::ready(const std::string& account) const {
    std::lock_guard lock(m_mutex);
    return m_ready.contains(account);
}

void PlatformStore::playerJoined(const std::string& account) {
    prepare(account); // nothing to do when the server prepared them
}

void PlatformStore::playerLeft(const std::string& account) {
    std::lock_guard lock(m_mutex);
    m_players.erase(account);
    m_ready.erase(account);
    std::erase_if(m_passes, [&](const auto& p) { return p.first == account; });
}

void PlatformStore::flush(double seconds) {
    std::unique_lock lock(m_mutex);
    m_idle.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return m_jobs.empty() && !m_busy; });
}

void PlatformStore::run() {
    while (true) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_jobs.empty()) return; // stopping, nothing left
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_busy = true;
        }
        if (job.kind == Job::Kind::Passes) {
            auto passes = m_client.serverPasses(job.account);
            std::lock_guard lock(m_mutex);
            if (!passes) {
                log::warn("Reading the passes of player {} failed: {}", job.account, passes.error().message);
            } else if (m_players.contains(job.account)) {
                for (const std::string& p : passes.value()) m_passes.insert({job.account, p});
            }
            // Without an answer they play anyway; their passes count again next time.
            if (m_players.contains(job.account)) m_ready.insert(job.account);
        } else {
            auto paid = m_client.serverBuy(job.account, job.product.id);
            runtime::PurchaseOutcome out;
            out.prompt = job.prompt;
            out.account = job.account;
            out.product = job.product.id;
            out.ok = static_cast<bool>(paid);
            if (!paid) {
                const auto code = paid.error().code;
                out.message = code == ErrorCode::IoError ? std::string("The store cannot be reached. Nothing was charged.")
                                                         : paid.error().message;
                log::info("Purchase of {} by player {} did not happen: {}", job.product.id, job.account,
                          paid.error().message);
            }
            std::lock_guard lock(m_mutex);
            if (out.ok && job.product.kind == project::ProductKind::Pass) m_passes.insert({job.account, job.product.id});
            m_outcomes.push_back(std::move(out));
        }
        {
            std::lock_guard lock(m_mutex);
            m_busy = false;
        }
        m_idle.notify_all();
    }
}

} // namespace px::online
