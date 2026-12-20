# SPDX-License-Identifier: MIT

# CSS colour: parsing, colour spaces and conversion, relative colour syntax, OKLCH and the named
# colours. Pure math over the core vocabulary.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_color STATIC
    color.cpp
    math_function.cpp
    color_functions.cpp
    color_spaces.cpp
    color_relative.cpp
    color_relative_origin.cpp
    color_relative_substitute.cpp
    color_space_convert.cpp
    color_interpolation.cpp
    color_names.cpp
    color_oklch.cpp)

target_include_directories(tessera_style_color
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_color PUBLIC cxx_std_23)
target_link_libraries(tessera_style_color PUBLIC tessera_value)
