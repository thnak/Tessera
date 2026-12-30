# SPDX-License-Identifier: MIT
#
# tessera_add_dev_app (docs/guides/dev-tool.md): an app's development binary, which runs its TSX
# through the interpreter with its real C++ services. It is EXCLUDE_FROM_ALL and never installed;
# the app's own targets gain nothing from it (ADR-140 section 7).

# tessera_add_dev_app(<target> APP <library> SOURCES <dev_app.cpp>... [ROOT <dir>])
#
# APP is the app's library (its services and generated types); SOURCES define
# `tessera::dev::make_app`. Does nothing when this Tessera has no dev tool (an installed SDK).
function(tessera_add_dev_app target)
    cmake_parse_arguments(ARG "" "APP;ROOT" "SOURCES;LIBRARIES" ${ARGN})
    if (ARG_UNPARSED_ARGUMENTS OR NOT ARG_APP OR NOT ARG_SOURCES)
        message(FATAL_ERROR
            "tessera_add_dev_app(<target> APP <library> SOURCES <files> [ROOT <dir>] "
            "[LIBRARIES <libs>])")
    endif ()
    if (NOT TARGET tessera_dev_core)
        message(STATUS "Tessera: no dev tool in this build; ${target} is not defined")
        return()
    endif ()
    if (NOT ARG_ROOT)
        set(ARG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    endif ()
    get_filename_component(_root "${ARG_ROOT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    set(_bridge "${CMAKE_CURRENT_BINARY_DIR}/${target}_bridge.cpp")
    set(_stamp "${_bridge}.stamp")
    file(GLOB_RECURSE _inputs CONFIGURE_DEPENDS
        "${_root}/ui/*.tsx" "${_root}/ui/*.ts" "${_root}/ui/services.json" "${_root}/tessera.json")
    # The generator writes only a changed file, so a text edit of a screen recompiles nothing.
    add_custom_command(
        OUTPUT "${_stamp}"
        BYPRODUCTS "${_bridge}"
        COMMAND $<TARGET_FILE:tessera_dev_bridge> "${_root}" --out "${_bridge}"
        COMMAND ${CMAKE_COMMAND} -E touch "${_stamp}"
        DEPENDS tessera_dev_bridge ${_inputs}
        COMMENT "Generating the service bridge of ${target}"
        VERBATIM)
    add_custom_target(${target}_bridge DEPENDS "${_stamp}")

    add_executable(${target} EXCLUDE_FROM_ALL ${ARG_SOURCES} "${_bridge}")
    add_dependencies(${target} ${target}_bridge ${ARG_APP})
    target_link_libraries(${target} PRIVATE ${ARG_APP} tessera_dev_core ${ARG_LIBRARIES})
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_definitions(${target} PRIVATE TESSERA_DEV_PROJECT_DIR="${_root}")
endfunction()
