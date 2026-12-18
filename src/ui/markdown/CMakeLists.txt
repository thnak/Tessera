# SPDX-License-Identifier: MIT

add_library(tessera_markdown STATIC
    parser_blocks.cpp
    parser_block_syntax.cpp
    parser_inline.cpp
    parser_inline_links.cpp
    parser.cpp
    parser_table.cpp
    markdown_binding.cpp
    render_blocks.cpp
    render_inlines.cpp)

target_include_directories(tessera_markdown PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_markdown PUBLIC
    tessera_scene
    PRIVATE
    tessera_paint)

target_compile_features(tessera_markdown PUBLIC cxx_std_23)
