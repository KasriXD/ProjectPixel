# px-studio: the desktop editor (Dear ImGui on SDL3). The editor model lives
# in engine/editor (px::editor) and is tested without UI; this folder is the UI.
# The icons (tools/studio_icons.py) and the interface fonts are compiled in.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFiles.cmake")
px_embed_files(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/StudioFiles.generated.cpp"
    NAMESPACE px::studio::embedded FUNCTION findStudioFile HEADER StudioFiles.hpp
    FILES "icons.png=${CMAKE_CURRENT_SOURCE_DIR}/icons.png=image/png"
          "icons.txt=${CMAKE_CURRENT_SOURCE_DIR}/icons.txt=text/plain"
          "Inter-Regular.ttf=${PROJECT_SOURCE_DIR}/third_party/fonts/inter/Inter-Regular.ttf=font/ttf"
          "Inter-SemiBold.ttf=${PROJECT_SOURCE_DIR}/third_party/fonts/inter/Inter-SemiBold.ttf=font/ttf"
          "JetBrainsMono-Regular.ttf=${PROJECT_SOURCE_DIR}/third_party/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf=font/ttf")
add_executable(px_studio
    main.cpp
    StudioApp.cpp
    StudioSettings.cpp
    FileDialogs.cpp
    UiHelpers.cpp
    HierarchyPanel.cpp
    InspectorPanel.cpp
    ViewportPanel.cpp
    AnimationEditorPanel.cpp
    AssetsPanel.cpp
    GraphEditorPanel.cpp
    TilesetEditorPanel.cpp
    ConsolePanel.cpp
    ScriptEditorPanel.cpp
    ShaderEditorPanel.cpp
    NormalMapPanel.cpp
    CodeEditorView.cpp
    ProjectSettingsPanel.cpp
    TouchControlsPanel.cpp
    LayersPanel.cpp
    ToolboxPanel.cpp
    MultiplayerTest.cpp
    RendererCompare.cpp
    SharedIds.cpp
    PlatformPanel.cpp
    Icons.cpp
    StartPage.cpp
    Ribbon.cpp
    Theme.cpp
    GuideView.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/StudioFiles.generated.cpp")
target_include_directories(px_studio PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(px_studio PROPERTIES OUTPUT_NAME px-studio)
target_link_libraries(px_studio PRIVATE px::editor px::render px::platform_sdl px::online px_imgui)
px_target_defaults(px_studio)
px_windows_resources(px_studio studio "${PX_PRODUCT_NAME} Studio: make games")
target_compile_definitions(px_studio PRIVATE
    PX_EXAMPLES_DIR="${PX_EXAMPLES_DIR}"
    PX_LIBRARY_DIR="${CMAKE_SOURCE_DIR}/library"
    PX_TEMPLATES_DIR="${CMAKE_SOURCE_DIR}/templates"
    PX_DOCS_DIR="${CMAKE_SOURCE_DIR}/docs"
    # Where the build puts the programs Studio starts for multiplayer tests
    # (a package keeps them next to px-studio instead).
    PX_SERVER_PATH="$<TARGET_FILE:px_server>"
    PX_PLAYER_PATH="$<TARGET_FILE:px_player>")
add_dependencies(px_studio px_server px_player)

if(WIN32)
    # Windowed application without a console in release builds.
    set_target_properties(px_studio PROPERTIES WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>)
endif()
