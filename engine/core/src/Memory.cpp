#include "px/core/Memory.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <fstream>
#include <string>
#endif

namespace px {

ProcessMemory processMemory() {
    ProcessMemory m;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        m.resident = counters.WorkingSetSize;
        m.peak = counters.PeakWorkingSetSize;
    }
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) ==
        KERN_SUCCESS) {
        m.resident = info.resident_size;
        m.peak = info.resident_size_max;
    }
#elif defined(__linux__)
    // Linux and Android: VmRSS and VmHWM ("high water mark") in kB.
    std::ifstream status("/proc/self/status");
    std::string key;
    while (status >> key) {
        std::uint64_t kb = 0;
        if (key == "VmRSS:" && status >> kb) {
            m.resident = kb * 1024;
        } else if (key == "VmHWM:" && status >> kb) {
            m.peak = kb * 1024;
        }
        status.ignore(1 << 16, '\n');
    }
#endif
    return m;
}

} // namespace px
