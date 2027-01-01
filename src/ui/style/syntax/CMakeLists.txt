# SPDX-License-Identifier: MIT

# Tokenizer, stylesheet AST parser and `@import` handling. The tokenizer is its own target so the
# compiler can scan a CSS module without the rest of the engine.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

# The CSS tokenizer is scene-free (it includes only its own header, the header-only parse counters, `<cstdlib>` and `<string>`), so
# it is
# its own target: the compiler's CSS-module scan tokenizes a module file without linking the scene
# graph, the cascade or the rest of the style engine.
add_library(tessera_css_tokenizer STATIC tokenizer.cpp)
target_include_directories(tessera_css_tokenizer PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_css_tokenizer PUBLIC cxx_std_23)

add_library(tessera_style_syntax STATIC
    parser.cpp
    css_import.cpp
    keyframes.cpp)

target_include_directories(tessera_style_syntax
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_syntax PUBLIC cxx_std_23)
target_link_libraries(tessera_style_syntax PUBLIC tessera_css_tokenizer tessera_value)
