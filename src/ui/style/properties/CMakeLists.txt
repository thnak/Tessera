# SPDX-License-Identifier: MIT

# The property registry, shorthand expansion, cascade, computed style, inheritance, `@supports` and
# the typed readers over a computed style. The registry and the cascade reference each other, so
# they are one library.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_properties STATIC
    accent_signal.cpp
    cascade.cpp
    computed_style.cpp
    computed_style_text.cpp
    style_interner.cpp
    matched_style_memo.cpp
    inherited_property.cpp
    # The effective-style view of a computed style: the delta merged with the shared defaults, as a
    # two-range merge that allocates nothing (issue #735, slice F).
    cascade_properties.cpp
    cascade_typed_readers.cpp
    cascade_aggregate.cpp
    font_size.cpp
    property_mask.cpp
    property_background.cpp
    property_list_style.cpp
    property_text_decoration.cpp
    property_container.cpp
    property_font.cpp
    property_font_variant.cpp
    text_decoration.cpp
    cursor_value.cpp
    grid_style.cpp
    grid_areas.cpp
    interaction_style.cpp
    interaction_values.cpp
    logical_properties.cpp
    var_color.cpp
    deferred_shorthand.cpp
    property_registry.cpp
    property_registry_expand.cpp
    property_registry_extra.cpp
    property_value_validation.cpp
    # The registry's initial values, indexed by the stable small id a computed style's delta is read
    # against (issue #735, slices E and F). Its own translation unit so the registry table and the
    # lookup stay under the source line limit.
    style_defaults.cpp
    # The node half of SafeArea (safe-area-v1.md sections 3 and 11, issue #408): the `tsafe` token
    # parsing and the one padding/margin writer the app host AND the design-time preview both call.
    # It lives here so the two layout consumers share one implementation instead of a preview-only
    # copy, which is the "no parallel layout path" rule in issue #408.
    safe_area_style.cpp
    # The layout half of a computed style, as a digest (issue #735, slice A). It lives here rather
    # than in `tessera_layout` because layout depends on style, not the other way round; the layout
    # signature folds it in and the layout-unchanged gate compares it across a restyle.
    layout_digest.cpp
    scroll_snap_style.cpp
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
target_link_libraries(tessera_style_properties PUBLIC tessera_style_text tessera_style_layout tessera_style_var tessera_style_selector)
