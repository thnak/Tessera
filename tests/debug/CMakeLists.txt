# SPDX-License-Identifier: MIT
#
# gdb pretty-printer batch test (issue #1843). Linux-only: the scripts also support lldb (see
# docs/guides/debugging.md), but CI installs gdb on the Linux lane. The probe compiles with
# `-g -O0` in every configuration so the test reads source values in Release CI too; a missing gdb
# skips with CTest's SKIP_RETURN_CODE 77 (the lane installs gdb, so an absent one is a clean skip
# for a developer machine).

find_package(Python3 COMPONENTS Interpreter QUIET)
find_program(TESSERA_GDB_EXECUTABLE NAMES gdb)

add_executable(tessera_debug_probe
    ${PROJECT_SOURCE_DIR}/tests/debug/gdb_probe.cpp)
target_link_libraries(tessera_debug_probe PRIVATE tessera_scene tessera_paint)
target_compile_features(tessera_debug_probe PRIVATE cxx_std_23)
target_compile_options(tessera_debug_probe PRIVATE -g -O0 -fno-omit-frame-pointer)
# A polymorphic class such as `Node` or `RemoteImageBinding` gets its type in the debug info only
# from the TU that holds its key function, and those are the libraries, built without `-g` in
# Release. Emit the full class types here so the printers see the members.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(tessera_debug_probe PRIVATE -femit-class-debug-always)
elseif (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(tessera_debug_probe PRIVATE -fstandalone-debug)
endif ()

if (TARGET Python3::Interpreter)
    set(_tessera_debug_python "${Python3_EXECUTABLE}")
else ()
    set(_tessera_debug_python "python3")
endif ()

add_test(NAME debug_printers_gdb
    COMMAND "${_tessera_debug_python}" -B
            ${PROJECT_SOURCE_DIR}/tests/debug/run_gdb_printer_test.py
            --gdb "${TESSERA_GDB_EXECUTABLE}"
            --printer ${PROJECT_SOURCE_DIR}/tools/debug/tessera-gdb.py
            --probe $<TARGET_FILE:tessera_debug_probe>
            --work ${CMAKE_CURRENT_BINARY_DIR}/debug_printers_gdb-work
            --cwd ${PROJECT_SOURCE_DIR})
set_tests_properties(debug_printers_gdb PROPERTIES SKIP_RETURN_CODE 77)
