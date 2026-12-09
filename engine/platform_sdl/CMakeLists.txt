# SDL3 implementation of windowing, input, sound and the 2D renderer.
# This is the only engine module that includes SDL headers.
px_add_module(platform_sdl
    SOURCES
        src/SdlAudio.cpp
        src/SdlKeys.cpp
        src/GpuRenderer2D.cpp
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

# The GPU renderer's shaders for Direct3D 12 (docs/gpu-renderer.md): the HLSL
# that tools/build_shaders.py wrote, compiled to DXBC by the Windows SDK's fxc
# (no tool outside Windows makes it). Without fxc (MinGW builds), Windows
# draws through Vulkan where a graphics driver offers it.
if(WIN32 AND MSVC)
    set(_px_pf86 "ProgramFiles(x86)") # the variable's name has brackets in it
    set(_px_kits "$ENV{${_px_pf86}}/Windows Kits/10/bin")
    file(GLOB _px_fxc_dirs LIST_DIRECTORIES true "${_px_kits}/10.*")
    list(SORT _px_fxc_dirs ORDER DESCENDING)
    set(_px_fxc_hints "$ENV{WindowsSdkVerBinPath}x64")
    if(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
        list(APPEND _px_fxc_hints "${_px_kits}/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64")
    endif()
    foreach(_dir IN LISTS _px_fxc_dirs)
        list(APPEND _px_fxc_hints "${_dir}/x64")
    endforeach()
    find_program(PX_FXC fxc HINTS ${_px_fxc_hints} "${_px_kits}/x64")
    if(PX_FXC)
        set(_px_dxbc_dir "${CMAKE_CURRENT_BINARY_DIR}/dxbc")
        file(MAKE_DIRECTORY "${_px_dxbc_dir}")
        set(_px_dxbc_headers)
        # (shader, Direct3D profile, C++ name): the shaders tools/build_shaders.py writes.
        foreach(_shader IN ITEMS "sprite.vert|vs_5_1|kSpriteVertDxbc" "sprite.frag|ps_5_1|kSpriteFragDxbc"
                                 "pixelart.frag|ps_5_1|kPixelArtFragDxbc" "material.frag|ps_5_1|kMaterialFragDxbc" "halve.frag|ps_5_1|kHalveFragDxbc"
                                 "effects.frag|ps_5_1|kEffectsFragDxbc")
            string(REPLACE "|" ";" _parts "${_shader}")
            list(GET _parts 0 _file)
            list(GET _parts 1 _profile)
            list(GET _parts 2 _name)
            string(REPLACE "." "_" _stem "${_file}")
            set(_out "${_px_dxbc_dir}/${_stem}_dxbc.h")
            set(_src "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${_file}.hlsl")
            add_custom_command(OUTPUT "${_out}"
                COMMAND "${PX_FXC}" /nologo /T ${_profile} /E main /O3 /Vn ${_name} /Fh "${_out}" "${_src}"
                DEPENDS "${_src}"
                COMMENT "fxc: ${_file}.hlsl for Direct3D 12"
                VERBATIM)
            list(APPEND _px_dxbc_headers "${_out}")
        endforeach()
        target_sources(px_platform_sdl PRIVATE ${_px_dxbc_headers})
        target_include_directories(px_platform_sdl PRIVATE "${_px_dxbc_dir}")
        target_compile_definitions(px_platform_sdl PRIVATE PX_GPU_DXBC=1)
        message(STATUS "GPU renderer: Direct3D 12 shaders with ${PX_FXC}")
    else()
        message(STATUS "GPU renderer: no fxc found, so no Direct3D 12 shaders (Vulkan only on Windows)")
    endif()
endif()
