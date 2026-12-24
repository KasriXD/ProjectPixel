#include "px/core/Crash.hpp"

#include <cstdio>
#include <cstdlib>
#include <utility>

#if defined(_MSC_VER) && defined(_DEBUG)
#define PX_REPORT_CRASHES 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// (After windows.h, which it needs.)
#include <windows.h>

#include <crtdbg.h>
#include <dbghelp.h>

#include <array>
#include <csignal>
#include <cstddef>
#include <cstdint>

#pragma comment(lib, "dbghelp.lib")
#endif

namespace px {

#if defined(PX_REPORT_CRASHES)

namespace {

struct Stack {
    std::array<DWORD64, 64> at{}; // where each function is, the innermost first
    std::size_t count = 0;
};

// Follows the calls back from `context`. Asks for no memory: the thread may have been stopped
// in the middle of asking for some.
Stack stackOf(CONTEXT context) {
    Stack stack;
#if defined(_M_X64)
    while (stack.count < stack.at.size() && context.Rip != 0) {
        stack.at[stack.count++] = context.Rip;
        DWORD64 base = 0;
        if (PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr); function != nullptr) {
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler, &frame, nullptr);
        } else { // it calls nothing and keeps nothing: only the way back is on the stack
            context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
            context.Rsp += sizeof(DWORD64);
        }
    }
#else
    (void)context;
#endif
    return stack;
}

void print(const Stack& stack) {
    const HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(process, nullptr, TRUE);
    for (std::size_t i = 0; i < stack.count; ++i) {
        // (The way back is the instruction after the call.)
        const DWORD64 address = i == 0 ? stack.at[i] : stack.at[i] - 1;
        alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 500> memory{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(memory.data());
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 499;
        const bool named = SymFromAddr(process, address, nullptr, symbol) != FALSE;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD column = 0;
        const bool placed = SymGetLineFromAddr64(process, address, &column, &line) != FALSE;
        std::fprintf(stderr, "    %s (%s:%lu)\n", named ? symbol->Name : "?", placed ? line.FileName : "?",
                     placed ? line.LineNumber : 0ul);
    }
}

[[noreturn]] void endWith(const char* problem, const Stack& stack) {
    static std::atomic<DWORD> s_ending{0};
    DWORD nobody = 0;
    if (!s_ending.compare_exchange_strong(nobody, GetCurrentThreadId())) {
        if (nobody == GetCurrentThreadId()) std::_Exit(3); // something is wrong with telling it, too
        Sleep(INFINITE);                                   // another thread is telling
    }
    std::fprintf(stderr, "CRASH: %s\n", problem);
    print(stack);
    std::fflush(stderr);
    std::_Exit(3);
}

[[noreturn]] void endHere(const char* problem) {
    CONTEXT context{};
    RtlCaptureContext(&context);
    endWith(problem, stackOf(context));
}

int onReport(int type, char* message, int*) {
    if (type == _CRT_WARN) return FALSE;
    endHere(message != nullptr ? message : "a check of the C++ library");
}

LONG WINAPI onException(EXCEPTION_POINTERS* info) {
    std::array<char, 80> problem{};
    constexpr DWORD kCppException = 0xE06D7363;
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    std::snprintf(problem.data(), problem.size(),
                  code == kCppException ? "a C++ exception that nobody caught (%08lX)" : "exception %08lX", code);
    endWith(problem.data(), stackOf(*info->ContextRecord));
}

} // namespace

void reportCrashesOnConsole() {
    if (IsDebuggerPresent()) return;
    _set_error_mode(_OUT_TO_STDERR); // assert()
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    for (const int type : {_CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(type, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
    }
    _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, onReport);
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t) {
        endHere("a function of the C library was given something it cannot take");
    });
    std::signal(SIGABRT, [](int) { endHere("abort()"); });
    SetUnhandledExceptionFilter(onException);
}

#else

void reportCrashesOnConsole() {}

#endif

Watchdog::Watchdog(std::chrono::seconds limit, std::string doing) : m_limit(limit), m_doing(std::move(doing)) {
#if defined(PX_REPORT_CRASHES)
    m_watched =
        OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
#endif
#if !defined(__EMSCRIPTEN__) // browsers: one thread, and the page says when it hangs
    m_thread = std::thread([this] { watch(); });
#endif
}

Watchdog::~Watchdog() {
    {
        const std::lock_guard lock(m_mutex);
        m_done = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
#if defined(PX_REPORT_CRASHES)
    if (m_watched != nullptr) CloseHandle(m_watched);
#endif
}

void Watchdog::watch() {
    // Many short looks instead of one long wait: a computer that slept in between counts as one.
    constexpr int kLooks = 20;
    const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(m_limit) / kLooks;
    unsigned before = m_beats.load(std::memory_order_relaxed);
    int quiet = 0;
    std::unique_lock lock(m_mutex);
    for (;;) {
        if (m_wake.wait_for(lock, wait, [this] { return m_done; })) return;
        const unsigned now = m_beats.load(std::memory_order_relaxed);
        quiet = now == before ? quiet + 1 : 0;
        before = now;
        if (quiet < kLooks) continue;
        std::fprintf(stderr, "HANGS: %s, nothing has happened for %lld seconds\n", m_doing.c_str(),
                     static_cast<long long>(m_limit.count()));
#if defined(PX_REPORT_CRASHES)
        Stack stack;
        if (m_watched != nullptr && SuspendThread(m_watched) != static_cast<DWORD>(-1)) {
            CONTEXT context{};
            context.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(m_watched, &context)) stack = stackOf(context);
            ResumeThread(m_watched);
        }
        print(stack);
#endif
        std::fflush(stderr);
        std::_Exit(3);
    }
}

} // namespace px
