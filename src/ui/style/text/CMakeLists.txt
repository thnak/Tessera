# SPDX-License-Identifier: MIT

# Text, font and list value grammars: font features and variants, text flow, counters and list
# styles.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_text STATIC
    font_misc_values.cpp
    list_style.cpp
    counters.cpp
    font_variant.cpp
    text_readers.cpp
    font_feature_values.cpp
    font_feature_values_parse.cpp
    font_variant_alternates.cpp
    text_flow_values.cpp)

target_include_directories(tessera_style_text
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_text PUBLIC cxx_std_23)
target_link_libraries(tessera_style_text PUBLIC tessera_value tessera_style_query)
