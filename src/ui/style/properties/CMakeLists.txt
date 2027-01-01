# SPDX-License-Identifier: MIT

# The property registry, shorthand expansion, the cascade, inheritance and `@supports`: what produces
# a computed style. The value itself and its readers are the `computed` area below this one. The
# registry and the cascade reference each other, so they are one library.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_properties STATIC
    accent_signal.cpp
    cascade.cpp
    style_interner.cpp
    matched_style_memo.cpp
    inherited_property.cpp
    font_size.cpp
    property_mask.cpp
    property_background.cpp
    property_list_style.cpp
    property_text_decoration.cpp
    property_container.cpp
    property_font.cpp
    property_font_variant.cpp
    grid_areas.cpp
    interaction_values.cpp
    logical_properties.cpp
    var_color.cpp
    deferred_shorthand.cpp
    property_registry.cpp
    property_registry_expand.cpp
    property_registry_extra.cpp
    property_value_validation.cpp
    property_background_validation.cpp
    # The node half of SafeArea (safe-area-v1.md sections 3 and 11, issue #408): the `tsafe` token
    # parsing and the one padding/margin writer the app host AND the design-time preview both call.
    # It lives here so the two layout consumers share one implementation instead of a preview-only
    # copy, which is the "no parallel layout path" rule in issue #408.
    safe_area_style.cpp
    property_all.cpp
    property_outline.cpp
    ui_misc_values.cpp
    supports.cpp
    supports_parser.cpp
    var_resolve.cpp)

target_include_directories(tessera_style_properties
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_properties PUBLIC cxx_std_23)
target_link_libraries(tessera_style_properties PUBLIC tessera_scene tessera_style_values tessera_style_transform tessera_style_assign tessera_style_computed tessera_style_text tessera_style_layout tessera_style_var tessera_style_selector)
