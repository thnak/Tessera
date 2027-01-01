# SPDX-License-Identifier: MIT
#
# tessera_add_component_library compiles a developer class in the build that scaffolds it, and never
# one the target (or a target it links) already lists (gap V-23). Only the codegen target is built.
#
# Inputs: CLI, WORK_DIR, SOURCE_ROOT, GENERATOR, CXX_COMPILER.

if (NOT DEFINED CLI OR NOT DEFINED WORK_DIR OR NOT DEFINED SOURCE_ROOT OR NOT DEFINED GENERATOR
        OR NOT DEFINED CXX_COMPILER)
    message(FATAL_ERROR
        "developer_sources.cmake needs CLI, WORK_DIR, SOURCE_ROOT, GENERATOR, CXX_COMPILER")
endif ()

set(_project "${WORK_DIR}/project")
file(REMOVE_RECURSE "${WORK_DIR}")
file(WRITE "${_project}/ui/Badge.tsx"
    "export function Badge() {\n  return <Text>badge</Text>;\n}\n")
file(WRITE "${_project}/ui/App.tsx"
    "import { Badge } from \"./Badge\";\n\n"
    "export function App() {\n  return <View><Badge /></View>;\n}\n")
file(WRITE "${_project}/tessera.json"
    "{\"schemaVersion\": 3, \"app\": {\"name\": \"fixture\", \"namespace\": \"com.example.fixture\"}}\n")
file(WRITE "${_project}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.24)
project(developer_sources_fixture LANGUAGES CXX)
include("${SOURCE_ROOT}/cmake/TesseraApp.cmake")
set(_listed "")
if (MODE STREQUAL "glob")
    file(GLOB _listed CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
endif ()
add_library(none INTERFACE)
tessera_add_component_library(fixture TSX ui/App.tsx SOURCES ${_listed} LIBRARIES none)
if (MODE STREQUAL "elsewhere")
    # One class is added after the call, the other comes from a linked target.
    target_sources(fixture PRIVATE src/App.cpp)
    add_library(logic STATIC EXCLUDE_FROM_ALL src/Badge.cpp)
    target_link_libraries(fixture PUBLIC logic)
elseif (MODE STREQUAL "genex")
    # Two files in one generator expression, and a linked target of a directory added later.
    target_sources(fixture PRIVATE "$<$<BOOL:1>:${CMAKE_CURRENT_SOURCE_DIR}/src/App.cpp;${CMAKE_CURRENT_SOURCE_DIR}/src/Badge.cpp>")
elseif (MODE STREQUAL "later")
    target_link_libraries(fixture PUBLIC logic)
    add_subdirectory(logic)
endif ()
]=])
file(WRITE "${_project}/logic/CMakeLists.txt"
    "add_library(logic STATIC EXCLUDE_FROM_ALL ../src/App.cpp ../src/Badge.cpp)\n")

function (run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE _result OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if (NOT _result EQUAL 0)
        message(FATAL_ERROR "${ARGN} failed:\n${_out}\n${_err}")
    endif ()
endfunction ()

# Builds the codegen target in `binary` and checks which classes the developer unit compiles.
function (expect_unit binary)
    run("${CMAKE_COMMAND}" --build "${binary}" --target fixture_codegen)
    file(READ "${binary}/generated/fixture_developer.cpp" _unit)
    foreach (_class IN ITEMS App Badge)
        string(FIND "${_unit}" "/src/${_class}.cpp\"" _at)
        if (_class IN_LIST ARGN AND _at EQUAL -1)
            message(FATAL_ERROR "${_class} is not compiled by the developer unit:\n${_unit}")
        elseif (NOT _class IN_LIST ARGN AND NOT _at EQUAL -1)
            message(FATAL_ERROR "${_class} would be compiled twice:\n${_unit}")
        endif ()
    endforeach ()
endfunction ()

foreach (_mode IN ITEMS glob unlisted elsewhere genex later)
    set(_binary "${WORK_DIR}/${_mode}")
    # "elsewhere" lists the classes by name, so it runs on the ones the earlier modes scaffolded.
    run("${CMAKE_COMMAND}" -S "${_project}" -B "${_binary}" -G "${GENERATOR}"
        "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}" "-DSOURCE_ROOT=${SOURCE_ROOT}" "-DMODE=${_mode}"
        "-DTESSERA_CODEGEN_EXECUTABLE=${CLI}")
    if (_mode STREQUAL "glob")
        expect_unit("${_binary}" App Badge) # the build that scaffolds them
        # The glob now sees both files: the list changes and the unit lets them go.
        run("${CMAKE_COMMAND}" --build "${_binary}" --target fixture_codegen)
        expect_unit("${_binary}")
    elseif (_mode STREQUAL "unlisted")
        expect_unit("${_binary}" App Badge)
    else ()
        expect_unit("${_binary}")
    endif ()
endforeach ()

# A deleted developer class leaves the unit on the next build, without a touched TSX.
set(_binary "${WORK_DIR}/unlisted")
file(REMOVE "${_project}/src/Badge.cpp")
run("${CMAKE_COMMAND}" --build "${_binary}" --target fixture_codegen)
file(READ "${_binary}/generated/fixture_developer.cpp" _unit)
if (NOT EXISTS "${_project}/src/Badge.cpp" AND _unit MATCHES "/src/Badge\\.cpp")
    message(FATAL_ERROR "the deleted Badge.cpp is still included:\n${_unit}")
endif ()
