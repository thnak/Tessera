# SPDX-License-Identifier: MIT

# The transform text grammar and the evaluation of a parsed transform into a matrix. Self-contained
# (no colour, no aggregate dispatch): the paint pass and the frame's interpolation read it.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_transform STATIC
    transform.cpp
    transform_eval.cpp)

target_include_directories(tessera_style_transform
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_transform PUBLIC cxx_std_23)
target_link_libraries(tessera_style_transform PUBLIC tessera_value)
