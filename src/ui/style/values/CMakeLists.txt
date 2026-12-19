# SPDX-License-Identifier: MIT

# Typed value grammars and tables: gradients, layers, masks, filters, transforms, shadows, clip
# paths, outlines, SVG paint, aggregate values, typed parse/tables and the computed-value
# representation.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_values STATIC
    backdrop_filter.cpp
    blend_mode.cpp
    filter_value.cpp
    computed_value_text.cpp
    computed_value.cpp
    aggregate_table.cpp
    aggregate_values.cpp
    clip_path_values.cpp
    shadow_values.cpp
    transform_value.cpp
    transform_eval.cpp
    gradient.cpp
    background_layers.cpp
    layer_geometry.cpp
    mask_layers.cpp
    gradient_internal.cpp
    gradient_mixed.cpp
    gradient_linear.cpp
    gradient_radial.cpp
    gradient_conic.cpp
    outline_values.cpp
    svg_paint_values.cpp
    transform.cpp)

target_include_directories(tessera_style_values
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_values PUBLIC cxx_std_23)
target_link_libraries(tessera_style_values PUBLIC tessera_style_color tessera_style_syntax tessera_style_query)
