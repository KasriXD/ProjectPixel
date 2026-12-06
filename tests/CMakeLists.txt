add_executable(px_tests
    test_main.cpp
    test_core.cpp
    test_crypto.cpp
    test_assets.cpp
    test_scene.cpp
    test_physics.cpp
    test_project.cpp
    test_runtime.cpp
    test_render.cpp
    test_scripting.cpp
    test_editor.cpp
    test_markdown.cpp
    test_code_editor.cpp
    test_services.cpp
    test_client_scripts.cpp
    test_chat.cpp
    test_touch_layout.cpp
    test_screens.cpp
    test_performance.cpp
    test_multiplayer.cpp
    test_net.cpp
    test_sandbox.cpp
    test_secure.cpp
    test_netgame.cpp
    test_lan.cpp
    test_prefabs.cpp
    test_animation.cpp
    test_tilesets.cpp
    test_graphs.cpp
    test_packages.cpp
    test_websocket.cpp
    test_audio.cpp
    test_avatar.cpp
    test_engine_power.cpp)

target_link_libraries(px_tests PRIVATE
    px_doctest
    px::core px::crypto px::assets px::avatar px::scene px::physics px::project px::scripting px::runtime px::net px::audio px::render
    px::editor px::fontbake)
target_compile_definitions(px_tests PRIVATE
    PX_EXAMPLES_DIR="${PX_EXAMPLES_DIR}"
    PX_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    PX_DOCS_DIR="${CMAKE_SOURCE_DIR}/docs"
    PX_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    PX_LIBRARY_DIR="${CMAKE_SOURCE_DIR}/library"
    PX_TEMPLATES_DIR="${CMAKE_SOURCE_DIR}/templates")
px_target_defaults(px_tests)
if(PX_ENABLE_PLATFORM)
    target_sources(px_tests PRIVATE test_accounts.cpp test_operations.cpp test_platform.cpp test_social.cpp
        test_website.cpp test_store.cpp)
    target_link_libraries(px_tests PRIVATE px::online px_platform_service px_httplib)
    target_compile_definitions(px_tests PRIVATE PX_HAVE_PLATFORM=1
        PX_HEADLESS_EXE="$<TARGET_FILE:px_headless>"
        PX_SERVER_EXE="$<TARGET_FILE:px_server>")
    add_dependencies(px_tests px_headless px_server)
    if(PX_ENABLE_TLS)
        target_compile_definitions(px_tests PRIVATE PX_HAVE_TLS=1)
    endif()
endif()
if(EMSCRIPTEN)
    target_link_options(px_tests PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
endif()

# One CTest entry per doctest test case would be nicer; one entry keeps CI simple.
add_test(NAME unit_tests COMMAND px_tests)

# End-to-end: play the example level headlessly with a scripted route.
# Coins, the moving platform and the win condition are Luau scripts; the
# level must be completed without any script errors, and what a player would
# hear (mixed without a device) must not be silence.
add_test(NAME example_platformer_playthrough
    COMMAND px_headless "${PX_EXAMPLES_DIR}/platformer"
            --input-script "${PX_EXAMPLES_DIR}/platformer/tests/full_run.input"
            --expect-level-complete --expect-no-script-errors
            --audio-out "${CMAKE_CURRENT_BINARY_DIR}/platformer_run.wav" --expect-sound)

# The same for the top-down example: key, gate, gems, stairs.
add_test(NAME example_topdown_playthrough
    COMMAND px_headless "${PX_EXAMPLES_DIR}/topdown"
            --input-script "${PX_EXAMPLES_DIR}/topdown/tests/full_run.input"
            --expect-level-complete --expect-no-script-errors
            --audio-out "${CMAKE_CURRENT_BINARY_DIR}/topdown_run.wav" --expect-sound)

# Both examples stay within the budgets for cheap phones (docs/performance.md#budgets).
add_test(NAME example_budgets_platformer COMMAND px_headless "${PX_EXAMPLES_DIR}/platformer" --budgets)
add_test(NAME example_budgets_topdown COMMAND px_headless "${PX_EXAMPLES_DIR}/topdown" --budgets)

# Multiplayer end-to-end: a server and three clients in one process over a
# simulated network with latency, jitter and loss; client 1 plays the
# top-down route and the server must see the level completed.
add_test(NAME net_simulated_playthrough
    COMMAND px_headless "${PX_EXAMPLES_DIR}/topdown" --net-test --clients 3
            --latency 60 --jitter 15 --loss 5
            --input-script "${PX_EXAMPLES_DIR}/topdown/tests/full_run.input"
            --expect-joined --expect-level-complete --expect-no-script-errors)

# The same over real UDP sockets on 127.0.0.1 (ENet), and the dedicated
# server program starting and stopping.
if(PX_ENABLE_ENET)
    add_test(NAME net_udp_localhost
        COMMAND px_headless "${PX_EXAMPLES_DIR}/platformer" --net-test --udp --port 27950
                --clients 2 --ticks 300 --expect-joined)
    add_test(NAME server_starts_and_stops
        COMMAND px_server "${PX_EXAMPLES_DIR}/platformer" --port 27951 --ticks 120)
    # A player whose connection is lost for 12 s comes back to their place.
    add_test(NAME net_reconnect_localhost
        COMMAND "${CMAKE_COMMAND}" -DSERVER=$<TARGET_FILE:px_server> -DBOT=$<TARGET_FILE:px_headless>
                "-DPROJECT=${PX_EXAMPLES_DIR}/topdown" -DPORT=27952 -P "${CMAKE_CURRENT_SOURCE_DIR}/net_reconnect.cmake")
endif()

# Smoke test for the real client with no display: SDL's "dummy" video driver
# and software renderer, 120 deterministic frames, then a screenshot.
# (The "offscreen" driver is not used: on macOS SDL makes its windows OpenGL
# windows by default, and offscreen OpenGL needs EGL, which macOS lacks.)
if(PX_BUILD_CLIENT AND NOT EMSCRIPTEN)
    add_test(NAME player_smoke_headless_display
        COMMAND px_player "${PX_EXAMPLES_DIR}/platformer"
                --frames 120 --screenshot "${CMAKE_CURRENT_BINARY_DIR}/player_smoke.png")
    set_tests_properties(player_smoke_headless_display PROPERTIES
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy")
endif()

# The SDL platform's devices (docs/input-devices.md): SDL's virtual gamepads
# (sticks, buttons, rumble), fingers with ids and the screen's density.
if(PX_BUILD_CLIENT AND NOT EMSCRIPTEN)
    add_executable(px_sdl_tests test_sdl_platform.cpp)
    target_link_libraries(px_sdl_tests PRIVATE px_doctest px::core px::platform_sdl)
    px_target_defaults(px_sdl_tests)
    add_test(NAME sdl_platform_devices COMMAND px_sdl_tests)
    set_tests_properties(sdl_platform_devices PROPERTIES
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy")
endif()

# The launcher (docs/launcher.md), without a platform: it opens, starts the
# first game on this device (60 frames), gets the window back and draws 60
# frames of its own. tools/launcher/launcher_check.sh tests it with a platform.
if(PX_LAUNCHER_ENABLED)
    add_test(NAME launcher_smoke_headless_display
        COMMAND px_player --launcher --open local:0 --frames 60
                --screenshot "${CMAKE_CURRENT_BINARY_DIR}/launcher_smoke.png")
    set_tests_properties(launcher_smoke_headless_display PROPERTIES
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy;PX_PLATFORM_DIR=${CMAKE_CURRENT_BINARY_DIR}/launcher_smoke_data"
        PASS_REGULAR_EXPRESSION "Launcher finished 60 frames")
    # The launcher on phones (docs/launcher.md#on-a-phone): its first page on
    # an iPhone SE upright and an iPhone 14 Pro sideways (notch and home bar),
    # checked: buttons a finger can tap, nothing cut off or under the notch.
    foreach(phone "iphone-se;upright" "iphone-14-pro;sideways")
        list(GET phone 0 device)
        list(GET phone 1 held)
        add_test(NAME launcher_phone_${device}_${held}
            COMMAND px_player --launcher --device ${device} --held ${held} --frames 30 --check-layout)
        set_tests_properties(launcher_phone_${device}_${held} PROPERTIES
            ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy;PX_PLATFORM_DIR=${CMAKE_CURRENT_BINARY_DIR}/launcher_phone_data"
            PASS_REGULAR_EXPRESSION "Launcher layout on the login page: .*fingers.*no problems")
    endforeach()
endif()

# Studio smoke test: the real editor UI with SDL's "dummy" video driver. It
# opens the example project, selects and creates entities, opens the script
# editor and project settings, undoes everything, plays for two seconds and
# checks that a coin was collected; nothing is saved. See docs/studio.md.
if(PX_STUDIO_ENABLED)
    add_test(NAME studio_smoke_headless_display
        COMMAND px_studio "${PX_EXAMPLES_DIR}/platformer" --smoke-test
                --screenshot "${CMAKE_CURRENT_BINARY_DIR}/studio_smoke.png"
                --picture "${CMAKE_CURRENT_BINARY_DIR}/studio_picture.png")
    set_tests_properties(studio_smoke_headless_display PROPERTIES
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy"
        TIMEOUT 300)
    # A new creator's first minutes: the welcome screen, "Start the Tutorial",
    # a hero, ground, coins and rules from the Toolbox, playing until the
    # level is complete, saving (docs/start-here.md).
    add_test(NAME studio_tutorial_reset COMMAND "${CMAKE_COMMAND}" -E rm -rf "${CMAKE_CURRENT_BINARY_DIR}/tutorial-projects")
    add_test(NAME studio_tutorial_headless_display
        COMMAND px_studio --smoke-test --projects-folder "${CMAKE_CURRENT_BINARY_DIR}/tutorial-projects"
                --welcome-screenshot "${CMAKE_CURRENT_BINARY_DIR}/studio_welcome.png"
                --screenshot "${CMAKE_CURRENT_BINARY_DIR}/studio_tutorial.png")
    set_tests_properties(studio_tutorial_reset PROPERTIES FIXTURES_SETUP studio_tutorial)
    set_tests_properties(studio_tutorial_headless_display PROPERTIES
        FIXTURES_REQUIRED studio_tutorial
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_FRAMEBUFFER_ACCELERATION=0;SDL_AUDIO_DRIVER=dummy"
        TIMEOUT 300)
endif()
