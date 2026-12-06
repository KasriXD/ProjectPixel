cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# Naming: the product name is temporary. Code uses the neutral "px" prefix;
# the user-facing name lives only in PX_PRODUCT_NAME (see docs/adr/0001).
# ---------------------------------------------------------------------------
set(PX_PRODUCT_NAME "Project Pixel" CACHE STRING "User-facing product name (temporary)")

# Apple's libc++ only provides floating-point std::to_chars / std::format from
# macOS 13.3 and iOS 16.3.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "16.3" CACHE STRING "Minimum iOS version")
else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version")
endif()

project(px
    VERSION 0.31.0
    DESCRIPTION "2D user-generated game platform: engine, runtime and tools"
    LANGUAGES C CXX)

# iPhones: the vibration code is Objective-C++ (engine/platform_sdl/src/IosHaptics.mm).
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Visual Studio: the C++ runtime is linked into the programs, so the download
# runs on a PC without the Visual C++ Redistributable (docs/start-here.md).
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(PX_BUILD_CLIENT "Build the SDL3 client (player). OFF gives a headless, graphics-free build." ON)
option(PX_BUILD_STUDIO "Build Studio, the desktop editor (requires PX_BUILD_CLIENT; not for the browser)" ON)
option(PX_BUILD_TESTS "Build the automated test suite" ON)
option(PX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(PX_ENABLE_SANITIZERS "Build with AddressSanitizer + UndefinedBehaviorSanitizer (GCC/Clang)" OFF)
if(EMSCRIPTEN)
    set(PX_ENABLE_ENET OFF CACHE BOOL "UDP multiplayer transport (ENet); browsers cannot use UDP" FORCE)
else()
    option(PX_ENABLE_ENET "UDP multiplayer transport (ENet)" ON)
endif()

if(EMSCRIPTEN)
    set(PX_ENABLE_PLATFORM OFF CACHE BOOL "Platform service (px-platform) and platform clients" FORCE)
else()
    option(PX_ENABLE_PLATFORM "Platform service (px-platform) and platform clients (HTTP, SQLite)" ON)
endif()
option(PX_ENABLE_TLS "HTTPS and secure WebSockets (Mbed TLS) for the platform and its clients" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# WebAssembly (Emscripten) builds - experimental, see docs/platform-support.md#browser.
if(EMSCRIPTEN)
    # Luau and the project-file parser report errors with C++ exceptions,
    # which Emscripten disables unless asked.
    add_compile_options(-fexceptions)
    add_link_options(-fexceptions -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576)
endif()
include(PxCompilerOptions)
include(PxDependencies)
if(WIN32)
    enable_language(RC) # program icons and version details
    include(PxWindowsResources)
else()
    function(px_windows_resources)
    endfunction()
endif()

# Studio needs the SDL client and a desktop platform.
if(PX_BUILD_STUDIO AND PX_BUILD_CLIENT AND PX_ENABLE_PLATFORM AND NOT EMSCRIPTEN)
    set(PX_STUDIO_ENABLED ON)
else()
    set(PX_STUDIO_ENABLED OFF)
endif()

# The player's launcher (log in, browse games, friends, play) needs the
# platform client; the browser has the platform's own page instead.
if(PX_BUILD_CLIENT AND PX_ENABLE_PLATFORM AND NOT EMSCRIPTEN)
    set(PX_LAUNCHER_ENABLED ON)
else()
    set(PX_LAUNCHER_ENABLED OFF)
endif()

# Location of the bundled example projects, used for dev defaults and tests.
set(PX_EXAMPLES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/examples")

add_subdirectory(third_party)
add_subdirectory(engine)
add_subdirectory(apps)
# The platform service runs on servers (phones and tablets only use it).
if(PX_ENABLE_PLATFORM AND NOT ANDROID AND NOT IOS)
    add_subdirectory(services)
endif()

if(PX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "${PX_PRODUCT_NAME} ${PROJECT_VERSION}: client=${PX_BUILD_CLIENT} studio=${PX_STUDIO_ENABLED} launcher=${PX_LAUNCHER_ENABLED} udp=${PX_ENABLE_ENET} platform=${PX_ENABLE_PLATFORM} tls=${PX_ENABLE_TLS} tests=${PX_BUILD_TESTS} sanitizers=${PX_ENABLE_SANITIZERS}")
