# SPDX-License-Identifier: MIT

# Compiled, prepared and static stylesheets, the stylesheet blob format, the user-agent sheet and
# the scene-side style attachment, capture and memo.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_stylesheet STATIC
    # Typed `NodeMetadata` inline-style setters (ADR-085 slice 6); they call this library's
    # canonical text/parse helpers, so they cannot live in `tessera_scene`.
    inline_style_setters.cpp
    typed_tables_box.cpp
    compile_diagnostics.cpp
    scene_style_counters.cpp
    component_parts.cpp
    compiled_stylesheet.cpp
    compiled_stylesheet_append.cpp
    compiled_stylesheet_match.cpp
    # The component-host `display: contents` default (issue #1237, ADR-136), split out so the
    # cascade file stays under the source-size gate.
    host_display.cpp
    static_stylesheet_flatten.cpp
    static_stylesheet_materialize.cpp
    static_stylesheet_emit.cpp
    prepared_stylesheet.cpp
    prepared_stylesheet_media.cpp
    scope_prelude.cpp
    scope_resolve.cpp
    compiled_stylesheet_attached.cpp
    scene_style_attach.cpp
    stylesheet_blob_read.cpp
    stylesheet_blob_write.cpp
    attribute_declarations.cpp
    scene_style.cpp
    slot_table.cpp
    scene_style_capture.cpp
    ua_stylesheet.cpp)

target_include_directories(tessera_style_stylesheet
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_stylesheet PUBLIC cxx_std_23)
target_link_libraries(tessera_style_stylesheet PUBLIC tessera_scene tessera_style_properties)
