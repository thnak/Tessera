# SPDX-License-Identifier: MIT
#
# Fixture of cmake/TesseraAddOns.cmake (ADR-082 slice 4): an application whose tessera.json lists
# one add-on carrying native sources, a shader and assets. The executable proves each one is
# reachable: the native include and source link, glslc produced SPIR-V, and the embedded asset set
# holds the add-on's files. Driven by tests/cmake/add_ons/run.cmake.
cmake_minimum_required(VERSION 3.24)
project(add_on_fixture CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include("${TESSERA_SOURCE_DIR}/cmake/TesseraAddOns.cmake")

tessera_add_on_files(add_on_outputs add_on_inputs NAMESPACE fixture
                     GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
                     PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/project")
list(LENGTH add_on_outputs output_count)
if (NOT output_count EQUAL 2)
    message(FATAL_ERROR "expected the stylesheet and shader headers, got: ${add_on_outputs}")
endif ()

# The asset bundle type is header-plus-one-source in the framework; the fixture compiles that one
# file instead of configuring the whole framework.
add_executable(add_on_fixture main.cpp
    "${TESSERA_SOURCE_DIR}/src/ui/assets/asset_bundle.cpp")
target_include_directories(add_on_fixture PRIVATE "${TESSERA_SOURCE_DIR}/include")
tessera_apply_add_ons(add_on_fixture PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/project")
