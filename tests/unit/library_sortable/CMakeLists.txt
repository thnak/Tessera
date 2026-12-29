# SPDX-License-Identifier: MIT
#
# Interaction test of the Sortable and Kanban components (role, name, pointer and keyboard drag, move
# buttons, focus): the gallery's SortablePage is compiled with the shipped library TSX by the real
# `tessera_codegen_cli` and driven under `tessera_testing`'s `TestApp` with the behaviour harness.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli OR NOT TARGET tessera_testing)
    return()
endif ()

set(_lib ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
set(_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_page ${PROJECT_SOURCE_DIR}/samples/gallery/SortablePage.tsx)
set(_components Sortable SortableItem Kanban KanbanColumn KanbanCard VisuallyHidden)

set(_inputs ${_gen}/src/SortablePage.tsx)
set(_deps ${_page})
set(_copies COMMAND ${CMAKE_COMMAND} -E copy ${_page} ${_gen}/src/SortablePage.tsx)
set(_outputs)
foreach (_name IN LISTS _components)
    list(APPEND _inputs ${_gen}/src/${_name}.tsx)
    list(APPEND _deps ${_lib}/${_name}.tsx)
    list(APPEND _copies COMMAND ${CMAKE_COMMAND} -E copy ${_lib}/${_name}.tsx ${_gen}/src/${_name}.tsx)
endforeach ()
foreach (_name IN ITEMS SortablePage LISTS _components)
    list(APPEND _outputs ${_gen}/${_name}.g.hpp ${_gen}/${_name}.hpp ${_gen}/${_name}.cpp)
endforeach ()

add_custom_command(
    OUTPUT ${_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_gen}/src
    ${_copies}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${_gen}
            --namespace librarysortable --salt librarysortable --root ${_gen}/src ${_inputs}
    DEPENDS tessera_codegen_cli ${_deps}
    COMMENT "Generating the Sortable and Kanban test page"
    VERBATIM)

add_executable(library_sortable_tests sortable_tests.cpp ${_outputs})
target_include_directories(library_sortable_tests PRIVATE
    ${_gen} ${CMAKE_CURRENT_SOURCE_DIR}/../library_behaviour)
target_link_libraries(library_sortable_tests PRIVATE tessera_testing tessera_behavior)
target_compile_features(library_sortable_tests PRIVATE cxx_std_23)
target_compile_definitions(library_sortable_tests PRIVATE TESSERA_LIBRARY_DIR="${_lib}")
add_test(NAME library_sortable COMMAND library_sortable_tests)
