# SPDX-License-Identifier: MIT

# tessera_value: the style value vocabulary (property ids, interned names, the eight-byte typed
# value, its tables and the value types of the aggregate grammars) and the few functions a reader of
# a computed style calls. Parsing, colour science and the heavy printers live in the style areas
# above (docs/architecture/foundation-value.md). Standard library only: no other tessera target.

add_library(tessera_value STATIC
    symbol_table.cpp
    class_list.cpp
    static_names.cpp
    inline_value_tables.cpp
    color_value.cpp
    computed_value.cpp
    aggregate_table.cpp
    typed_print.cpp
    background_layer_equal.cpp
    gradient_stops.cpp
    gradient_mixed.cpp
    outline_values.cpp
    svg_stroke.cpp
    blend_mode.cpp
    layer_geometry.cpp
    # The standalone SVG path-data parser (issue #1322): its header already lives in
    # `foundation/value`, it uses only the standard library, and paint consumes it directly, so it
    # belongs on this side of the style/paint layering boundary.
    path_data_parse.cpp
    value_codec.cpp)

target_include_directories(tessera_value PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_value PUBLIC cxx_std_23)
