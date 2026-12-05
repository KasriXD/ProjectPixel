# SDL3 implementation of windowing, input, sound and the 2D renderer.
# This is the only engine module that includes SDL headers.
px_add_module(platform_sdl
    SOURCES
        src/SdlAudio.cpp
        src/SdlKeys.cpp
        src/SdlPlatform.cpp
        src/SdlRenderer2D.cpp
    DEPS
        px::core
        px::render
        px::audio
        SDL3::SDL3)

# iPhones: vibration through Core Haptics (SDL has no driver for the phone's
# motor there). OBJCXX is enabled in the top-level CMakeLists.txt for iOS.
if(IOS)
    target_sources(px_platform_sdl PRIVATE src/IosHaptics.mm)
    set_source_files_properties(src/IosHaptics.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-Wno-pedantic")
    target_link_libraries(px_platform_sdl PRIVATE "-framework UIKit" "-framework CoreHaptics")
endif()
