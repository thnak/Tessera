# SPDX-License-Identifier: MIT

# Media, container and viewport-unit queries plus the style and window environments they are
# evaluated against.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_query STATIC
    container_query.cpp
    media_query.cpp
    media_query_parse.cpp
    viewport_units.cpp
    length_math.cpp
    style_environment.cpp
    window_environment.cpp)

target_include_directories(tessera_style_query
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_query PUBLIC cxx_std_23)
target_link_libraries(tessera_style_query PUBLIC tessera_value tessera_hal_metrics)
