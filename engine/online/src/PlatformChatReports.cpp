#include "px/online/PlatformChatReports.hpp"

#include "px/core/Log.hpp"

#include <chrono>

namespace px::online {

PlatformChatReports::PlatformChatReports(PlatformClient client) : m_client(std::move(client)) {
    m_thread = std::thread([this] { run(); });
}

PlatformChatReports::~PlatformChatReports() {
    flush(5.0);
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    m_thread.join();
}

void PlatformChatReports::report(runtime::ChatReport report) {
    {
        std::lock_guard lock(m_mutex);
        if (m_queue.size() >= 100) return; // a flood is not worth more
        m_queue.push_back(std::move(report));
    }
    m_wake.notify_one();
}

void PlatformChatReports::flush(double seconds) {
    std::unique_lock lock(m_mutex);
    m_idle.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return m_queue.empty() && !m_busy; });
}

void PlatformChatReports::run() {
    std::unique_lock lock(m_mutex);
    while (true) {
        m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
        if (m_queue.empty() && m_stop) return;
        runtime::ChatReport report = std::move(m_queue.front());
        m_queue.pop_front();
        m_busy = true;
        lock.unlock();
        if (const Status sent = m_client.serverReportChat(report); !sent) {
            log::warn("Could not send a chat report about {} to the platform: {}", report.reportedName,
                      sent.error().message);
        }
        lock.lock();
        m_busy = false;
        if (m_queue.empty()) m_idle.notify_all();
    }
}

} // namespace px::online
