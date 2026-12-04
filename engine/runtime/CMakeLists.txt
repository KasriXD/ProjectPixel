# The runtime is the shared game simulation used by the client and, later,
# the dedicated server. It must never depend on graphics, windowing or audio.
px_add_module(runtime
    SOURCES
        src/ClientScripts.cpp
        src/GameLoader.cpp
        src/GameSession.cpp
        src/Input.cpp
        src/Leaderboards.cpp
        src/Store.cpp
        src/InputScript.cpp
        src/Movement.cpp
        src/PlayerData.cpp
        src/TouchControls.cpp
    DEPS
        px::core
        px::avatar
        px::scene
        px::physics
        px::project
        px::scripting)
