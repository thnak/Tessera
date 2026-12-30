# SPDX-License-Identifier: MIT
#
# Minimal external consumer of Tessera (issue #1846). Built four ways in CI and by
# scripts/check_consume.py:
#   1. installed package: find_package(Tessera CONFIG COMPONENTS ...) with CMAKE_PREFIX_PATH
#   2. FetchContent: -DTESSERA_USE_FETCHCONTENT=ON -DTESSERA_SOURCE_DIR=<checkout>
#   3. vcpkg overlay port (the toolchain's tessera port supplies find_package(Tessera))
#   4. Conan recipe (conan_toolchain + Tessera package config)
# The TSX compiler is wired by tessera_add_app(): it runs tessera_codegen as a build step and
# compiles the generated amalgamation, so this file never lists generated files by hand.

cmake_minimum_required(VERSION 3.24)
project(consume_minimal LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static linking is a hard requirement (ADR-012), including on MSVC.
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()

option(TESSERA_USE_FETCHCONTENT "Consume a Tessera checkout with FetchContent instead of find_package" OFF)
set(TESSERA_SOURCE_DIR "" CACHE PATH "Tessera checkout for the FetchContent route")

if (TESSERA_USE_FETCHCONTENT)
    if (NOT TESSERA_SOURCE_DIR)
        message(FATAL_ERROR "TESSERA_USE_FETCHCONTENT needs -DTESSERA_SOURCE_DIR=<checkout>")
    endif ()
    include(FetchContent)
    FetchContent_Declare(Tessera SOURCE_DIR "${TESSERA_SOURCE_DIR}")
    FetchContent_MakeAvailable(Tessera)
else ()
    find_package(Tessera CONFIG REQUIRED COMPONENTS element scene style testing)
    if (NOT Tessera_FOUND)
        message(FATAL_ERROR "find_package(Tessera) did not report Tessera_FOUND")
    endif ()
    foreach (_component IN ITEMS element scene style testing)
        if (NOT Tessera_${_component}_FOUND)
            message(FATAL_ERROR "find_package(Tessera COMPONENTS ...) missed ${_component}")
        endif ()
    endforeach ()
endif ()

tessera_add_app(consume_minimal_app
    ENTRY ui/App.tsx
    NAMESPACE minimal
    ROOT "${CMAKE_CURRENT_SOURCE_DIR}"
    SOURCES src/main.cpp src/App.cpp
    LIBRARIES Tessera::element Tessera::scene Tessera::style)

# The app's test binary. It alone links Tessera::testing; the app above never does.
tessera_add_app(consume_minimal_tests
    ENTRY ui/App.tsx
    NAMESPACE minimal
    ROOT "${CMAKE_CURRENT_SOURCE_DIR}"
    # Two apps over one root need their own outputs.
    GENERATED_DIR generated-tests
    VARIANT_MANIFEST tessera-variant-tests.json
    SOURCES tests/app_tests.cpp src/App.cpp
    LIBRARIES Tessera::element Tessera::scene Tessera::style Tessera::testing)
