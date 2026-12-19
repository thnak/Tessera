# SPDX-License-Identifier: MIT

# Foundations every other style area includes: ids, symbols, the typed-value vocabulary, small
# containers and counters. Header-led; it links the scene library because the node-side value types
# are shared with it.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_core STATIC
    math_function.cpp)

target_include_directories(tessera_style_core
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_core PUBLIC cxx_std_23)
target_link_libraries(tessera_style_core PUBLIC tessera_scene)
