# SPDX-License-Identifier: MIT

# Custom properties and `var()`: scanning, substitution, `@property` syntax and registration, typed
# custom-property values.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_var STATIC
    property_registration.cpp
    # The `@property` syntax grammar and canonical serializer, shared by registration-time
    # `initial-value` validation and typed computed values, plus the computed-value lookup/typing
    # entry point (issue #1307 V1.1).
    property_syntax.cpp
    custom_property_typed.cpp
    # Typed interpolation of a registered custom property (animation of `@property`).
    custom_property_interpolate.cpp
    var_scan.cpp)

target_include_directories(tessera_style_var
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_var PUBLIC cxx_std_23)
target_link_libraries(tessera_style_var PUBLIC tessera_style_color tessera_style_syntax tessera_style_query)
