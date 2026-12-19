# SPDX-License-Identifier: MIT

# The text-to-typed writers of a computed style: `ComputedStyle::set` and the registry's initial
# value table. They parse CSS text, so they sit above the value grammars; the readers of a style
# (layout, paint, text) do not link this area.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_assign STATIC
    computed_style_assign.cpp
    style_defaults_build.cpp)

target_include_directories(tessera_style_assign
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_assign PUBLIC cxx_std_23)
target_link_libraries(tessera_style_assign PUBLIC tessera_style_computed tessera_style_values)
