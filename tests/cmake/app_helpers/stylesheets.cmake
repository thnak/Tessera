# SPDX-License-Identifier: MIT
#
# STYLESHEETS of tessera_add_component_library (issue #1942): the sheets the app's C++ attaches are
# compiled into the style tables after the imported ones, in the listed order, including one outside
# the project root, and editing that one regenerates. Only the codegen target is built.
#
# Inputs: CLI, WORK_DIR, SOURCE_ROOT, GENERATOR, CXX_COMPILER.

if (NOT DEFINED CLI OR NOT DEFINED WORK_DIR OR NOT DEFINED SOURCE_ROOT OR NOT DEFINED GENERATOR
        OR NOT DEFINED CXX_COMPILER)
    message(FATAL_ERROR
        "stylesheets.cmake needs CLI, WORK_DIR, SOURCE_ROOT, GENERATOR, CXX_COMPILER")
endif ()

set(_project "${WORK_DIR}/project")
file(REMOVE_RECURSE "${WORK_DIR}")
file(WRITE "${_project}/ui/App.tsx"
    "import \"./imported.css\";\n\n"
    "export function App() {\n  return <View className=\"a\"></View>;\n}\n")
file(WRITE "${_project}/ui/imported.css" ".imported { width: 1px; }\n")
file(WRITE "${_project}/sheets/b.css" ".b { width: 2px; }\n")
file(WRITE "${_project}/sheets/a.css" ".a { width: 3px; }\n")
file(WRITE "${_project}/ui/last.css" ".last { width: 4px; }\n")
file(WRITE "${WORK_DIR}/shared.css" ".shared { width: 5px; }\n")
file(WRITE "${_project}/tessera.json"
    "{\"schemaVersion\": 3, \"app\": {\"name\": \"fixture\", \"namespace\": \"com.example.fixture\"}}\n")
file(WRITE "${_project}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.24)
project(stylesheets_fixture LANGUAGES CXX)
include("${SOURCE_ROOT}/cmake/TesseraApp.cmake")
add_library(none INTERFACE)
tessera_add_component_library(fixture TSX ui/App.tsx STYLESHEETS ${SHEETS} LIBRARIES none)
]=])

set(_binary "${WORK_DIR}/build")

function (configure sheets expected_result)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${_project}" -B "${_binary}" -G "${GENERATOR}"
            "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}" "-DSOURCE_ROOT=${SOURCE_ROOT}" "-DSHEETS=${sheets}"
            "-DTESSERA_CODEGEN_EXECUTABLE=${CLI}"
        RESULT_VARIABLE _result OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if (expected_result STREQUAL "ok" AND NOT _result EQUAL 0)
        message(FATAL_ERROR "configure failed:\n${_out}\n${_err}")
    elseif (NOT expected_result STREQUAL "ok" AND NOT _err MATCHES "${expected_result}")
        message(FATAL_ERROR "configure did not report ${expected_result}:\n${_out}\n${_err}")
    endif ()
endfunction ()

function (build expected_result)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_binary}" --target fixture_codegen
        RESULT_VARIABLE _result OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if (expected_result STREQUAL "ok" AND NOT _result EQUAL 0)
        message(FATAL_ERROR "build failed:\n${_out}\n${_err}")
    elseif (NOT expected_result STREQUAL "ok" AND NOT "${_out}${_err}" MATCHES "${expected_result}")
        message(FATAL_ERROR "build did not report ${expected_result}:\n${_out}\n${_err}")
    endif ()
endfunction ()

# The paths of kStaticStylesheets, in table order.
function (expect_tables)
    file(READ "${_binary}/generated/fixture_style_tables.hpp" _header)
    string(FIND "${_header}" "kStaticStylesheets" _at)
    string(SUBSTRING "${_header}" ${_at} -1 _table)
    string(REGEX MATCHALL "\\{ \"[^\"]*\"" _entries "${_table}")
    string(REGEX REPLACE "\\{ |\"" "" _paths "${_entries}")
    if (NOT _paths STREQUAL "${ARGN}")
        message(FATAL_ERROR "tables are ${_paths}, expected ${ARGN}")
    endif ()
endfunction ()

configure("sheets/*.css;../shared.css;ui/last.css" ok)
build(ok)
expect_tables(ui/imported.css sheets/a.css sheets/b.css ../shared.css ui/last.css)

# A sheet outside the root is an input of the rule.
file(READ "${_binary}/generated/fixture_style_tables.hpp" _before)
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.1) # coarse file timestamps
file(WRITE "${WORK_DIR}/shared.css" ".shared-edited { width: 6px; }\n")
build(ok)
file(READ "${_binary}/generated/fixture_style_tables.hpp" _after)
if (_before STREQUAL _after)
    message(FATAL_ERROR "editing ../shared.css did not regenerate the style tables")
endif ()

configure("sheets/*.css;missing/*.css" "matches no file")
configure("ui/imported.css" ok)
build("TESSERA_CSS_DUPLICATE_SHEET")
