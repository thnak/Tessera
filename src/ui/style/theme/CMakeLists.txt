# SPDX-License-Identifier: MIT

# Theme assets, the seed-to-token generator, contrast checks, theme sources and font packs.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_theme STATIC
    font_pack.cpp
    contrast.cpp
    theme_asset.cpp
    theme_asset_blob.cpp
    theme_generate.cpp
    theme_generate_json.cpp
    theme_generate_roles.cpp
    theme_generate_tokens.cpp
    theme_solve.cpp
    theme_source_build.cpp
    theme_source_parse.cpp
    theme_stylesheet.cpp)

target_include_directories(tessera_style_theme
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_theme PUBLIC cxx_std_23)
target_link_libraries(tessera_style_theme PUBLIC tessera_style_stylesheet)
# The theme asset is parsed at build time with the harness JSON decoder
# (docs/specs/stylesheet-v1.md section 9.1); the engine never parses it at run time.
target_link_libraries(tessera_style_theme PRIVATE tessera_harness)
