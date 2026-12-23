# SPDX-License-Identifier: MIT

# The build-host half of `tessera_prebake_glyphs` (cmake/TesseraGlyphs.cmake).
add_executable(tessera_glyph_bake glyph_bake.cpp)
target_link_libraries(tessera_glyph_bake PRIVATE tessera_text)
target_compile_features(tessera_glyph_bake PRIVATE cxx_std_23)
