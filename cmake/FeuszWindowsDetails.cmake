# SPDX-License-Identifier: GPL-3.0-or-later
# The icon and version of a Windows program, for Explorer, shortcuts and
# the Open with menu (which shows the description). Nothing elsewhere.
function(feusz_windows_details target description)
    if(NOT WIN32)
        return()
    endif()
    set(FEUSZ_RC_FILE "${target}.exe")
    set(FEUSZ_RC_DESCRIPTION "${description}")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/cmake/program.rc.in" "${rc}" @ONLY)
    set_source_files_properties("${rc}" PROPERTIES
        OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/src/app/appicon/feusz.ico")
    target_sources(${target} PRIVATE "${rc}")
endfunction()
