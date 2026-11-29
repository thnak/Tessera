# SPDX-License-Identifier: MIT
#
# ctest driver of the add-on build fixture: configure, build and run it.
#   cmake -DTESSERA_SOURCE_DIR=<repo> -DBINARY_DIR=<dir> -DGENERATOR=<name> -DBUILD_TYPE=<cfg> [-DGLSLC=<path>]
#         -P run.cmake
foreach (required TESSERA_SOURCE_DIR BINARY_DIR GENERATOR)
    if (NOT DEFINED ${required})
        message(FATAL_ERROR "run.cmake: -D${required}=... is required")
    endif ()
endforeach ()
if (NOT DEFINED BUILD_TYPE OR BUILD_TYPE STREQUAL "")
    set(BUILD_TYPE Debug)
endif ()

file(REMOVE_RECURSE "${BINARY_DIR}")
function(step description)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE _status OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    if (NOT _status EQUAL 0)
        message(FATAL_ERROR "${description} failed (${_status}):\n${_out}")
    endif ()
endfunction()

set(_extra "")
if (DEFINED GLSLC AND NOT GLSLC STREQUAL "")
    list(APPEND _extra "-DTESSERA_GLSLC=${GLSLC}")
endif ()
step("configure" ${CMAKE_COMMAND} -G "${GENERATOR}" -S "${TESSERA_SOURCE_DIR}/tests/cmake/add_ons"
     -B "${BINARY_DIR}" "-DTESSERA_SOURCE_DIR=${TESSERA_SOURCE_DIR}"
     "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" ${_extra})
step("build" ${CMAKE_COMMAND} --build "${BINARY_DIR}" --config ${BUILD_TYPE})

file(GLOB_RECURSE _exe "${BINARY_DIR}/add_on_fixture" "${BINARY_DIR}/add_on_fixture.exe")
list(GET _exe 0 _fixture)
step("run the fixture" "${_fixture}")

# The embed manifest is deterministic: package order, directory files sorted.
file(READ "${BINARY_DIR}/tessera_add_ons/add_on_fixture/add_on_assets.manifest" _manifest)
foreach (_name icons/a.svg icons/nested/n.svg fonts/f.txt)
    if (NOT _manifest MATCHES "${_name} = ")
        message(FATAL_ERROR "asset manifest lacks ${_name}:\n${_manifest}")
    endif ()
endforeach ()
message(STATUS "add_ons cmake fixture: ok")
