#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

// Programs that go wrong while nobody watches (tests, CI): they say where, and end.
namespace px {

// First thing in main(). Windows shows a box and waits for a click when a debug build's own
// checks find a mistake (an index past the end of a vector, abort(), a broken stack): a test
// nobody watches then waits until its time is up and tells nothing. From here on the message
// and the functions that led there go to the error output, and the program ends with an error.
// Nothing changes with a debugger attached, in release builds, and on other systems (which
// print such messages already).
void reportCrashesOnConsole();

// Ends the program with an error when beat() stays away for `limit`: something hangs. Says
// what it was `doing`, and on Windows debug builds where the thread that made the watchdog is.
class Watchdog {
public:
    Watchdog(std::chrono::seconds limit, std::string doing);
    ~Watchdog();
    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;

    void beat() noexcept { m_beats.fetch_add(1, std::memory_order_relaxed); }

private:
    void watch();

    std::chrono::seconds m_limit;
    std::string m_doing;
    std::atomic<unsigned> m_beats{0};
    [[maybe_unused]] void* m_watched = nullptr; // the thread that made it (Windows debug builds)
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_done = false;
    std::thread m_thread; // last: it uses all of the above
};

} // namespace px
