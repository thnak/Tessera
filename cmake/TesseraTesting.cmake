# SPDX-License-Identifier: MIT
#
# tessera_add_test_executable(<exe> TEST <ctest name>
#     SOURCES <files...> [LIBS <targets...>] [INCLUDES <dirs...>] [DEFS <definitions...>]
#     [FEATURES <compile features...>] [TEST_TAIL <arguments...>])
#
# One test executable and its ctest entry. Every argument is PRIVATE to the executable, LIBS keep the
# order given (it is the link order), and TEST_TAIL is appended to the test command line.
#
# Link a library for code more than one test needs: listing another target's sources here compiles
# them again for every test, which scripts/check_duplicate_sources.py rejects in CI
# (docs/design/build-time-analysis.md, "Duplicate compilation").
# iOS, tvOS and watchOS have no `system()`, so a test that drives a built CLI cannot even compile
# there. Such a target gets one translation unit that prints why it skipped.
function(tessera_skip_without_subprocess target)
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        set_property(TARGET ${target} PROPERTY SOURCES
            ${PROJECT_SOURCE_DIR}/tests/unit/subprocess_skip_main.cpp)
    endif ()
endfunction()

function(tessera_add_test_executable EXE)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "TEST" "SOURCES;LIBS;INCLUDES;DEFS;FEATURES;TEST_TAIL")
    if (NOT ARG_TEST)
        message(FATAL_ERROR "tessera_add_test_executable(${EXE}): TEST <name> is required")
    endif ()
    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "tessera_add_test_executable(${EXE}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif ()
    add_executable(${EXE} ${ARG_SOURCES})
    if (ARG_LIBS)
        target_link_libraries(${EXE} PRIVATE ${ARG_LIBS})
    endif ()
    if (ARG_INCLUDES)
        target_include_directories(${EXE} PRIVATE ${ARG_INCLUDES})
    endif ()
    if (ARG_DEFS)
        target_compile_definitions(${EXE} PRIVATE ${ARG_DEFS})
    endif ()
    if (ARG_FEATURES)
        target_compile_features(${EXE} PRIVATE ${ARG_FEATURES})
    endif ()
    add_test(NAME ${ARG_TEST} COMMAND ${EXE} ${ARG_TEST_TAIL})
endfunction ()
