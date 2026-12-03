# SPDX-License-Identifier: MIT

# layout_dump: sizeof, alignof, 64-byte cache-line count and key field offsets of the per-node
# objects the whole-tree passes touch (scripts/perf_report.py stores its output as layout.txt).
# A diagnostic, not part of any product: it reaches module-internal types, so it includes their
# src/ directories.
add_executable(tessera_layout_dump layout_dump.cpp)
target_include_directories(tessera_layout_dump PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/layout)
target_link_libraries(tessera_layout_dump PRIVATE tessera_layout tessera_style tessera_scene
    tessera_frame tessera_paint tessera_accessibility)
target_compile_features(tessera_layout_dump PRIVATE cxx_std_23)
