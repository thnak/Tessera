# SPDX-License-Identifier: MIT
#
# Drag and drop from TSX, end to end (ADR-091, issue #1324): the sample under samples/drag-and-drop
# is compiled by the real `tessera_codegen_cli` and driven under `tessera_testing`'s `TestApp`.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_dnd_src ${PROJECT_SOURCE_DIR}/samples/drag-and-drop)
set(_dnd_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_dnd_sources)
# One run per file; it also writes the row and card components the file declares.
set(_dnd_SortList SortRow)
set(_dnd_CardBoard Card)
foreach (_name SortList CardBoard)
    set(_child ${_dnd_${_name}})
    add_custom_command(
        OUTPUT ${_dnd_gen}/${_name}.g.hpp ${_dnd_gen}/${_name}.hpp ${_dnd_gen}/${_name}.cpp
               ${_dnd_gen}/${_child}.g.hpp ${_dnd_gen}/${_child}.hpp ${_dnd_gen}/${_child}.cpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_dnd_gen}
        COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                --out ${_dnd_gen} --namespace dndtsx --salt dndtsx ${_dnd_src}/${_name}.tsx
        DEPENDS tessera_codegen_cli ${_dnd_src}/${_name}.tsx
        COMMENT "Generating the drag-and-drop sample ${_name}"
        VERBATIM)
    list(APPEND _dnd_sources ${_dnd_gen}/${_name}.cpp ${_dnd_gen}/${_child}.cpp)
endforeach ()

add_executable(dnd_tsx_tests dnd_tests.cpp ${_dnd_sources})
target_include_directories(dnd_tsx_tests PRIVATE ${_dnd_gen})
target_link_libraries(dnd_tsx_tests PRIVATE tessera_testing tessera_behavior)
target_compile_definitions(dnd_tsx_tests PRIVATE
    TESSERA_DND_CSS="${_dnd_src}/drag-and-drop.css")
add_test(NAME dnd_tsx COMMAND dnd_tsx_tests)
