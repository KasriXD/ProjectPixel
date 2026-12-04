#pragma once

#include "px/online/PlatformClient.hpp"
#include "px/runtime/Chat.hpp"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// Chat reports from a platform's game server go to its moderators
// (docs/chat.md), sent on a thread of their own so the game never waits.
namespace px::online {

class PlatformChatReports final : public runtime::IChatReports {
public:
    // `client` must carry the server key.
    explicit PlatformChatReports(PlatformClient client);
    ~PlatformChatReports() override;
    PlatformChatReports(const PlatformChatReports&) = delete;
    PlatformChatReports& operator=(const PlatformChatReports&) = delete;

    void report(runtime::ChatReport report) override;
    // Waits until queued reports are sent, at most `seconds` (tests, shutdown).
    void flush(double seconds);

private:
    void run();
    PlatformClient m_client;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::condition_variable m_idle;
    std::deque<runtime::ChatReport> m_queue;
    bool m_busy = false;
    bool m_stop = false;
    std::thread m_thread;
};

} // namespace px::online
