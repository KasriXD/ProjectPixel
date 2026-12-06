# Dear ImGui (MIT), docking branch: Studio's user interface and px-player's
# launcher (not the games: they draw with the engine's renderer). Vendored by
# tools/update_imgui.py; version in VERSION and third_party/VERSIONS.md.
# px-headless, px-server and the browser player never link it.
add_library(px_imgui STATIC
    imgui.cpp
    imgui_demo.cpp
    imgui_draw.cpp
    imgui_tables.cpp
    imgui_widgets.cpp
    backends/imgui_impl_sdl3.cpp
    backends/imgui_impl_sdlrenderer3.cpp
    misc/cpp/imgui_stdlib.cpp
    # Ours: the item hooks the launcher's layout check uses (px_imgui_hooks.h).
    ../imgui_hooks/px_imgui_hooks.cpp)
target_include_directories(px_imgui SYSTEM PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/backends"
    "${CMAKE_CURRENT_SOURCE_DIR}/misc/cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../imgui_hooks")
# IMGUI_ENABLE_TEST_ENGINE: Dear ImGui reports the items it adds to
# px_imgui_hooks.cpp (only while a launcher test run asks; otherwise one
# flag test per item).
target_compile_definitions(px_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_ENABLE_TEST_ENGINE)
target_link_libraries(px_imgui PUBLIC SDL3::SDL3)
target_compile_features(px_imgui PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(px_imgui PRIVATE /W0)
else()
    target_compile_options(px_imgui PRIVATE -w)
endif()
if(PX_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(px_imgui PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()
