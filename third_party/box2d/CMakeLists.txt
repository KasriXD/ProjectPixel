# Box2D: rigid bodies for px_physics (docs/adr/0080-rigid-bodies-with-box2d.md).
# The sources are vendored unmodified by tools/update_box2d.py; this file is
# ours, as for the other vendored libraries.
include(sources.cmake)

add_library(px_box2d STATIC ${PX_BOX2D_SOURCES})
target_include_directories(px_box2d SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(px_box2d PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(px_box2d PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS YES
    POSITION_INDEPENDENT_CODE ON)

# The same steps must give the same result on every computer, phone and
# server: no multiplications fused with additions, whatever the processor can
# do (upstream's own rule, and the default on MSVC).
if(MSVC)
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_compile_options(px_box2d PRIVATE /clang:-ffp-contract=off -w)
    else()
        target_compile_options(px_box2d PRIVATE /fp:precise /w)
        if(CMAKE_C_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|X86)$")
            # Only used on processors that have it (Box2D asks at run time);
            # the results are the same either way.
            set_source_files_properties(src/contact_solver_w8.c PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
        endif()
    endif()
else()
    target_compile_options(px_box2d PRIVATE -ffp-contract=off -w)
    # Debug builds keep Box2D's own checks (its asserts) but not its slowness:
    # unoptimized, a pile of crates would not keep up with the game.
    target_compile_options(px_box2d PRIVATE "$<$<CONFIG:Debug>:-O2>")
endif()

# The browser player must start in browsers without WebAssembly SIMD too (a
# module that contains it does not load there), so Box2D's plain code is used.
if(EMSCRIPTEN)
    target_compile_definitions(px_box2d PRIVATE BOX2D_DISABLE_SIMD)
endif()

if(PX_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(px_box2d PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
endif()

if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    target_link_libraries(px_box2d PRIVATE Threads::Threads m)
endif()
