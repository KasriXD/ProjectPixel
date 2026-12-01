# Icons and version details of the Windows programs (apps/common/windows):
# what Explorer, the taskbar and a window's title bar show.
#
#   px_windows_resources(px_player player "Project Pixel Player: play games")
#
# The resource file is compiled in an object library of its own, so the
# programs' C++ warning options never reach the resource compiler.
function(px_windows_resources target icon description)
    if(NOT WIN32)
        return()
    endif()
    get_target_property(output ${target} OUTPUT_NAME)
    if(NOT output)
        set(output ${target})
    endif()
    set(PX_RC_ICON "${PROJECT_SOURCE_DIR}/apps/common/windows/${icon}.ico")
    set(PX_RC_DESCRIPTION "${description}")
    set(PX_RC_OUTPUT "${output}")
    configure_file("${PROJECT_SOURCE_DIR}/apps/common/windows/app.rc.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" @ONLY)
    add_library(${target}_resources OBJECT "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    target_link_libraries(${target} PRIVATE ${target}_resources)
endfunction()
