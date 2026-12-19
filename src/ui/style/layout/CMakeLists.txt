# SPDX-License-Identifier: MIT

# Style-side layout value grammars: grid templates, scroll snapping and touch action.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_layout STATIC
    grid_values.cpp
    grid_template.cpp
    grid_template_areas.cpp
    touch_action.cpp
    scroll_snap_values.cpp)

target_include_directories(tessera_style_layout
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_layout PUBLIC cxx_std_23)
target_link_libraries(tessera_style_layout PUBLIC tessera_style_query)
