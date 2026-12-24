configure_file(Version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/px/core/Version.hpp" @ONLY)

px_add_module(core
    SOURCES
        src/Color.cpp
        src/Crash.cpp
        src/FileSystem.cpp
        src/Guid.cpp
        src/Keys.cpp
        src/Log.cpp
        src/Math.cpp
        src/Memory.cpp
        src/Result.cpp
        src/Sandbox.cpp
        src/Time.cpp
        src/Utf8.cpp)

target_include_directories(px_core PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(WIN32)
    # GetProcessMemoryInfo (px/core/Memory.hpp).
    target_link_libraries(px_core PRIVATE psapi)
endif()
