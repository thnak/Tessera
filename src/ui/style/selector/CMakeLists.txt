# SPDX-License-Identifier: MIT

# Selector parsing, specificity, indexing, matching (including `:has()` and `::part()`) and
# printing.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_selector STATIC
    selector.cpp
    selector_locality.cpp
    selector_specificity.cpp
    selector_index.cpp
    selector_match.cpp
    selector_match_helpers.cpp
    selector_has.cpp
    selector_parts.cpp
    # The selector list printed back from its parsed form: the fallback for a sheet that arrived as
    # a blob, whose authored text is not carried (docs/specs/compiled-stylesheet-v1.md section 5).
    selector_text.cpp
    selector_support.cpp)

target_include_directories(tessera_style_selector
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_selector PUBLIC cxx_std_23)
target_link_libraries(tessera_style_selector PUBLIC tessera_style_syntax)
