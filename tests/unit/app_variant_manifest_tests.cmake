# SPDX-License-Identifier: MIT
#
# CTest for the app variant manifest merge (issue #1559): `tessera_app_variant.cmake` copies the
# engine manifest's configure-time fields and adds the sorted, unique used-hook array; invalid hook
# names and an engine manifest that already has hooks are refused.

foreach (_required SOURCE_DIR WORK_DIR)
    if (NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "app_variant_manifest_tests: -D${_required}=<dir> is required")
    endif ()
endforeach ()

set(_work "${WORK_DIR}")
file(REMOVE_RECURSE "${_work}")
file(MAKE_DIRECTORY "${_work}")

set(_engine "${_work}/engine-variant.json")
file(WRITE "${_engine}" "{
  \"schema\": \"tessera.variant/1\",
  \"version\": \"0.0.1\",
  \"os\": \"linux\",
  \"arch\": \"x86_64\",
  \"backends\": { \"vulkan\": true, \"d3d12\": false, \"metal\": false, \"webgpu\": false },
  \"isa\": { \"portable\": true, \"sse2\": true, \"avx2\": true, \"avx512\": false, \"neon\": false },
  \"features\": { \"thorvg\": false, \"sqlite\": false, \"tracing\": false }
}
")

set(_hooks "${_work}/hooks.txt")
file(WRITE "${_hooks}" "useTimeout\nuseState\nuseTimeout\nusePressFeedback\n")
set(_output "${_work}/tessera-variant.json")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DENGINE_MANIFEST=${_engine}"
        "-DHOOKS_FILE=${_hooks}"
        "-DOUTPUT=${_output}"
        -P "${SOURCE_DIR}/cmake/tessera_app_variant.cmake"
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _stdout
    ERROR_VARIABLE _stderr)
if (NOT _result EQUAL 0)
    message(FATAL_ERROR "app variant merge failed: ${_stdout}${_stderr}")
endif ()
file(READ "${_output}" _text)
string(JSON _schema GET "${_text}" schema)
if (NOT _schema STREQUAL "tessera.variant/1")
    message(FATAL_ERROR "the merged manifest lost its schema: '${_schema}'")
endif ()
string(JSON _version GET "${_text}" version)
if (NOT _version STREQUAL "0.0.1")
    message(FATAL_ERROR "the merged manifest lost its version: '${_version}'")
endif ()
string(JSON _count LENGTH "${_text}" hooks)
if (NOT _count EQUAL 3)
    message(FATAL_ERROR "the merged manifest should list 3 unique hooks, got ${_count}")
endif ()
string(JSON _first GET "${_text}" hooks 0)
string(JSON _second GET "${_text}" hooks 1)
string(JSON _third GET "${_text}" hooks 2)
if (NOT _first STREQUAL "usePressFeedback" OR NOT _second STREQUAL "useState" OR
    NOT _third STREQUAL "useTimeout")
    message(FATAL_ERROR "the hook array is not sorted unique: ${_first}, ${_second}, ${_third}")
endif ()

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DMANIFEST=${_output}"
        -DEXPECT_AVX512=false
        -DEXPECT_VULKAN=true
        -P "${SOURCE_DIR}/cmake/check_variant_manifest.cmake"
    RESULT_VARIABLE _check_result
    OUTPUT_VARIABLE _check_stdout
    ERROR_VARIABLE _check_stderr)
if (NOT _check_result EQUAL 0)
    message(FATAL_ERROR "the merged manifest fails the variant check: ${_check_stdout}${_check_stderr}")
endif ()

set(_bad_hooks "${_work}/bad-hooks.txt")
file(WRITE "${_bad_hooks}" "notAHook\n")
set(_bad_output "${_work}/bad-variant.json")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DENGINE_MANIFEST=${_engine}"
        "-DHOOKS_FILE=${_bad_hooks}"
        "-DOUTPUT=${_bad_output}"
        -P "${SOURCE_DIR}/cmake/tessera_app_variant.cmake"
    RESULT_VARIABLE _bad_result
    OUTPUT_QUIET
    ERROR_QUIET)
if (_bad_result EQUAL 0)
    message(FATAL_ERROR "a report with an invalid hook name must fail")
endif ()
if (EXISTS "${_bad_output}")
    message(FATAL_ERROR "a failed merge must not write the output manifest")
endif ()

set(_hooked_engine "${_work}/hooked-engine.json")
file(WRITE "${_hooked_engine}" "{
  \"schema\": \"tessera.variant/1\",
  \"version\": \"0.0.1\",
  \"os\": \"linux\",
  \"arch\": \"x86_64\",
  \"backends\": { \"vulkan\": true, \"d3d12\": false, \"metal\": false, \"webgpu\": false },
  \"isa\": { \"portable\": true, \"sse2\": true, \"avx2\": true, \"avx512\": false, \"neon\": false },
  \"features\": { \"thorvg\": false, \"sqlite\": false, \"tracing\": false },
  \"hooks\": [\"useState\"]
}
")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DENGINE_MANIFEST=${_hooked_engine}"
        "-DHOOKS_FILE=${_hooks}"
        "-DOUTPUT=${_work}/hooked-variant.json"
        -P "${SOURCE_DIR}/cmake/tessera_app_variant.cmake"
    RESULT_VARIABLE _hooked_result
    OUTPUT_QUIET
    ERROR_QUIET)
if (_hooked_result EQUAL 0)
    message(FATAL_ERROR "merging into a manifest that already has hooks must fail")
endif ()

message(STATUS "app variant manifest: ok")
