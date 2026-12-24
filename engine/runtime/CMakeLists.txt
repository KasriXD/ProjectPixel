# The runtime is the shared game simulation used by the client and, later,
# the dedicated server. It must never depend on graphics, windowing or audio.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFiles.cmake")
px_embed_files(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/RuntimeFiles.generated.cpp"
    NAMESPACE px::runtime::embedded FUNCTION findRuntimeFile HEADER RuntimeFiles.hpp
    FILES "blocked-words.txt=${CMAKE_CURRENT_SOURCE_DIR}/data/blocked-words.txt=text/plain")
px_add_module(runtime
    SOURCES
        src/Chat.cpp
        src/ClientScripts.cpp
        src/TextFilter.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/RuntimeFiles.generated.cpp"
        src/GameLoader.cpp
        src/GameSession.cpp
        src/Input.cpp
        src/Leaderboards.cpp
        src/Store.cpp
        src/InputScript.cpp
        src/Movement.cpp
        src/PlayerData.cpp
        src/ScenePhysics.cpp
        src/TouchControls.cpp
        src/TickBlend.cpp
        src/TextTyping.cpp
    DEPS
        px::core
        px::avatar
        px::scene
        px::physics
        px::project
        px::scripting
        px::text)
target_include_directories(px_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
