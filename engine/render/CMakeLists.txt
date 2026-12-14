# Backend-independent rendering: renderer interface, camera, text, and turning
# a scene into draw calls. Concrete backends (SDL today) live in platform_* modules.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFiles.cmake")
set(_px_fonts "${CMAKE_CURRENT_SOURCE_DIR}/fonts")
px_embed_files(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/BuiltInFontFiles.generated.cpp"
    NAMESPACE px::render::embedded FUNCTION findBuiltInFontFile HEADER BuiltInFontFiles.hpp
    FILES "pixel-default.png=${_px_fonts}/pixel-default.png=image/png"
          "pixel-default.font.json=${_px_fonts}/pixel-default.font.json=application/json")

px_add_module(render
    SOURCES
        src/AvatarTextures.cpp
        src/Camera2D.cpp
        src/Particles.cpp
        src/NormalLighting.cpp
        src/SceneRenderer.cpp
        src/Shadows.cpp
        src/ShapeTextures.cpp
        src/Presentation.cpp
        src/Renderer2D.cpp
        src/DeviceScreens.cpp
        src/EffectsMachine.cpp
        src/FrameRecorder.cpp
        src/ScaledRenderer.cpp
        src/ScreenEffects.cpp
        src/OutlineText.cpp
        src/Text.cpp
        src/TextureCache.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/BuiltInFontFiles.generated.cpp"
    DEPS
        px::core
        px::assets
        px::shading
        px::avatar
        px::scene
        px::project
        px::text)
target_include_directories(px_render PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
# Screen effects on the processor must do each multiply and add as its own
# rounded step, as the GPU renderer's effects shader does ("precise"), so both
# renderers work out the same colours (docs/screen-effects.md). They work on
# every pixel of the screen each frame, so they are optimised in Debug builds
# too (the picture checks run Debug builds; at -O0 one frame took half a
# second); GCC's -O2 then wrongly warns of null pointers inside std::vector.
if(NOT MSVC)
    set_source_files_properties(src/EffectsMachine.cpp PROPERTIES COMPILE_OPTIONS
                                "-ffp-contract=off;-O2;-Wno-null-dereference")
else()
    set_source_files_properties(src/EffectsMachine.cpp PROPERTIES COMPILE_OPTIONS "/fp:precise")
endif()

# Outline fonts' letters must come out the same on every device (docs/text.md
# #outline-fonts): each multiply and add its own rounded step.
if(NOT MSVC)
    set_source_files_properties(src/OutlineText.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
else()
    set_source_files_properties(src/OutlineText.cpp PROPERTIES COMPILE_OPTIONS "/fp:precise")
endif()
