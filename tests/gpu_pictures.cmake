# The GPU renderer's picture checks (docs/gpu-renderer.md#picture-checks):
# a game is played to the same frame with the GPU renderer and with the
# classic renderer on the same graphics interface (Vulkan, Direct3D 12 or
# Metal), and the two pictures must be the same, pixel for pixel.
#
#   cmake -DPLAYER=px-player -DHEADLESS=px-headless -DPROJECT=game-folder -DNAME=name
#         -DOUT=folder [-DSMOOTH=1] [-DMOVEMENT=smooth] -P gpu_pictures.cmake
#
# MOVEMENT=smooth plays a game with smooth movement (docs/smooth-movement.md):
# pixel-art sprites then mix two pixels where they meet inside a screen pixel
# (SDL's pixel-art scale mode), so it is judged like smooth art (SMOOTH=1);
# on Metal, at most 150 pixels may also be one colour step apart at whole
# scales (also for a game whose own setting is smooth movement).
#
# TIES=N: pixel art seen through a turned camera at an in-between zoom
# (docs/cameras.md#limits): where a screen pixel's middle falls exactly on
# the edge between two picture pixels, a graphics interface may pick either
# one. Off Vulkan (where the checks stay exact), up to N such pixels may
# differ, by any amount.
#
# METAL_STEPS=N: on Metal, up to N pixels may be one colour step apart (the
# effects scene: 40 of 518400 seen, where Metal rounds the effects' arithmetic
# its own way); elsewhere exact.
#
# Three pictures (four for smooth art): the start (120 frames), along the game's recorded route
# (900 frames) and the route on an iPhone 14 Pro's screen (a scale between
# whole numbers, the game inside the safe area); smooth games also on a small
# phone (where a large game shrinks to under half). Pixel games must match
# exactly everywhere. Smooth art (SMOOTH=1) must match exactly at whole
# scales; at a phone's in-between scale, smooth scaling may land one colour
# step apart in a few pixels (at most 30, by 1 of 255): SDL's own renderers
# differ from each other there by as much (ADR 0061).
#
# Where the GPU renderer or a GPU-backed classic renderer cannot run (no
# Vulkan, Direct3D 12 or Metal), the check says "GPU pictures skipped" and
# CTest counts it as skipped; with the environment variable
# PX_GPU_TESTS=required (set in CI on Linux) that is a failure instead.

set(route "${PROJECT}/tests/full_run.input")
set(movement_args "")
if(MOVEMENT)
    set(movement_args --movement ${MOVEMENT})
endif()
file(MAKE_DIRECTORY "${OUT}")
# What was found, one line a picture, for CI's log (tests that pass show no output).
set(summary "${OUT}/${NAME}.txt")
file(WRITE "${summary}" "")

# Linux: SDL's "offscreen" video driver, no window on the screen, with a real
# Vulkan swap chain (Mesa's lavapipe in CI). Windows and macOS: real windows.
if(CMAKE_HOST_UNIX AND NOT CMAKE_HOST_APPLE)
    set(ENV{SDL_VIDEO_DRIVER} offscreen)
endif()
# macOS shrinks a window that does not fit its screen (CI's is 1024 x 768),
# at a moment of its own, so two runs of a large game (1280 x 720) could end
# up a pixel or two apart in size. A window that fits: 960 x 540, the size
# of the other games' windows.
set(window_args "")
if(CMAKE_HOST_APPLE)
    set(window_args ",--window-size,960x540")
endif()
set(ENV{SDL_AUDIO_DRIVER} dummy)
unset(ENV{SDL_RENDER_DRIVER})

# A macro, so return() ends the whole check.
macro(skip why)
    if("$ENV{PX_GPU_TESTS}" STREQUAL "required")
        message(FATAL_ERROR "GPU pictures of ${NAME}: ${why} (PX_GPU_TESTS=required)")
    endif()
    message("GPU pictures skipped for ${NAME}: ${why}")
    file(APPEND "${summary}" "${NAME}: skipped: ${why}\n")
    return()
endmacro()

# One picture: run the player, return its log in `log_var`.
function(picture renderer file args log_var)
    execute_process(
        # Screen effects are worked out for the kept frame only: they keep
        # nothing between frames, and on software graphics (Windows' WARP,
        # lavapipe) or the processor under ASan they were most of the time.
        COMMAND "${PLAYER}" "${PROJECT}" --renderer ${renderer} --screenshot "${file}" --effects-on-last-frame
                ${args} ${movement_args}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        TIMEOUT 240)
    set(${log_var} "${out}${err}" PARENT_SCOPE)
    if(NOT result EQUAL 0 OR NOT EXISTS "${file}")
        set(${log_var} "${out}${err}\n(exit ${result}, no picture)" PARENT_SCOPE)
    endif()
endfunction()

# The shots: name | the player's options (split at commas) | the largest
# difference allowed in a colour | how many pixels may differ (-1: any).
set(shots
    "start|--frames,120${window_args}|0|-1"
    "route|--frames,900,--input-script,${route}${window_args}|0|-1")
if(SMOOTH)
    list(APPEND shots "phone|--device,iphone-14-pro,--frames,300,--input-script,${route}|1|30")
    # A small phone: a large game drawn at under half its size, from the
    # pictures' smaller copies (mipmaps, docs/high-resolution.md#mipmaps).
    list(APPEND shots "small|--device,android-small,--frames,300,--input-script,${route}|1|30")
else()
    list(APPEND shots "phone|--device,iphone-14-pro,--frames,300,--input-script,${route}|0|-1")
endif()

set(failed "")
set(nearly "")
foreach(shot ${shots})
    string(REPLACE "|" ";" parts "${shot}")
    list(GET parts 0 shot_name)
    list(GET parts 1 args)
    list(GET parts 2 max_difference)
    list(GET parts 3 max_differing)
    string(REPLACE "," ";" args "${args}")

    # The GPU renderer first: it says which graphics interface it found.
    set(gpu_file "${OUT}/${NAME}_${shot_name}_gpu.png")
    unset(ENV{SDL_RENDER_DRIVER})
    picture(gpu "${gpu_file}" "${args}" gpu_log)
    if(gpu_log MATCHES "the GPU renderer cannot run here: ([^\n]*)")
        skip("the GPU renderer cannot run here: ${CMAKE_MATCH_1}")
    endif()
    if(NOT gpu_log MATCHES "Renderer: GPU \\(([a-z0-9]+)")
        message("${gpu_log}")
        message(FATAL_ERROR "GPU pictures of ${NAME} (${shot_name}): the GPU renderer did not start")
    endif()
    set(driver "${CMAKE_MATCH_1}")
    # Pixel-art sampling (smooth movement) on Metal: Apple's shader compiler
    # rounds the mix of two picture pixels one colour step differently from
    # SDL's own Metal shader in a few pixels (20 of 518400 seen; 48 of 273048
    # in the shooter on a phone's screen, whose radar shrinks every sprite);
    # elsewhere (Vulkan, Direct3D 12) it is exact.
    if(driver STREQUAL "metal" AND (MOVEMENT STREQUAL "smooth" OR gpu_log MATCHES "Movement: smooth")
       AND max_difference LESS_EQUAL 1)
        set(max_difference 1)
        set(max_differing 150)
    endif()
    # Screen effects on Metal (METAL_STEPS, above): Apple's shader compiler
    # rounds some of the effects' arithmetic one colour step differently from
    # the processor, even when asked for exact maths (docs/screen-effects.md).
    if(driver STREQUAL "metal" AND METAL_STEPS GREATER 0 AND max_difference LESS_EQUAL 1)
        set(max_difference 1)
        if(max_differing EQUAL -1 OR max_differing LESS METAL_STEPS)
            set(max_differing ${METAL_STEPS})
        endif()
    endif()
    # Ties under a turned camera (TIES, above): seen once on Metal (1 pixel).
    if(TIES GREATER 0 AND NOT driver STREQUAL "vulkan")
        set(max_difference 255)
        set(max_differing ${TIES})
    endif()
    if(NOT EXISTS "${gpu_file}")
        message("${gpu_log}")
        message(FATAL_ERROR "GPU pictures of ${NAME} (${shot_name}): no picture from the GPU renderer")
    endif()

    # The classic renderer on the same interface (SDL's renderer of that name).
    set(classic_file "${OUT}/${NAME}_${shot_name}_classic.png")
    set(ENV{SDL_RENDER_DRIVER} ${driver})
    picture(classic "${classic_file}" "${args}" classic_log)
    unset(ENV{SDL_RENDER_DRIVER})
    if(NOT classic_log MATCHES "Renderer: classic \\(${driver}\\)" OR NOT EXISTS "${classic_file}")
        skip("SDL's classic renderer on ${driver} cannot run here")
    endif()

    set(compare_args --compare-pictures "${classic_file}" "${gpu_file}" --max-difference ${max_difference}
        --output "${OUT}/${NAME}_${shot_name}_where.png")
    if(NOT max_differing EQUAL -1)
        list(APPEND compare_args --max-differing ${max_differing})
    endif()
    execute_process(COMMAND "${HEADLESS}" ${compare_args} RESULT_VARIABLE same OUTPUT_VARIABLE said ERROR_VARIABLE said)
    string(STRIP "${said}" said)
    message("${NAME} ${shot_name} (${driver}): ${said}")
    file(APPEND "${summary}" "${NAME} ${shot_name} (${driver}): ${said}\n")
    if(NOT same EQUAL 0)
        list(APPEND failed "${shot_name}")
    elseif(NOT said MATCHES "are the same")
        list(APPEND nearly "${shot_name}")
    endif()
endforeach()

if(failed)
    message(FATAL_ERROR "GPU pictures of ${NAME}: the GPU renderer drew differently (${failed}); "
                        "the pictures are in ${OUT}")
endif()
if(nearly)
    message("GPU pictures of ${NAME}: the same as the classic renderer's, but for smooth scaling "
            "within the allowance (${nearly})")
else()
    message("GPU pictures of ${NAME}: the same as the classic renderer's, every pixel")
endif()
