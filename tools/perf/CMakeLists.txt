# SPDX-License-Identifier: MIT

# layout_dump: sizeof, alignof, 64-byte cache-line count and key field offsets of the per-node
# objects the whole-tree passes touch (scripts/perf_report.py stores its output as layout.txt).
# A diagnostic, not part of any product: it reaches module-internal types, so it includes their
# src/ directories.
add_executable(tessera_layout_dump layout_dump.cpp)
target_include_directories(tessera_layout_dump PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/layout)
target_link_libraries(tessera_layout_dump PRIVATE tessera_layout tessera_scene
    tessera_frame tessera_paint tessera_accessibility)
target_compile_features(tessera_layout_dump PRIVATE cxx_std_23)

# startup_probe: time to a window's first present, with and without a build-time glyph page
# (issue #1860). It also keeps tessera_prebake_glyphs exercised against a window app.
if (TARGET tessera_app_window AND TARGET tessera_glyph_bake)
    add_executable(tessera_startup_probe startup_probe.cpp)
    target_link_libraries(tessera_startup_probe PRIVATE tessera_app_window)
    target_compile_features(tessera_startup_probe PRIVATE cxx_std_23)
    tessera_prebake_glyphs(tessera_startup_probe
        NAMESPACE tessera::glyphs::startup_probe
        FONTS "${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        SIZES 14 16 24
        TEXT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/startup_text.txt")
endif ()
