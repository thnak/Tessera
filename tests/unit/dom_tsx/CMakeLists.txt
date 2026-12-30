# SPDX-License-Identifier: MIT
#
# DOM and browser substitutes from TSX, end to end (ADR-110, issue #1527). Each fixture under
# tests/fixtures/dom_tsx is compiled by the real `tessera_codegen_cli` at build time and mounted by
# the test under `tessera_testing`'s `TestApp`, so the generated C++ is proven to compile and run, not
# only to lower. Its own directory so the shared registry needs one `add_subdirectory`.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_dom_fixture_src ${PROJECT_SOURCE_DIR}/tests/fixtures/dom_tsx)
set(_dom_fixture_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_dom_fixture_names Profile Mirror Feed)

set(_dom_generated_outputs)
set(_dom_generated_sources)
foreach (_name IN LISTS _dom_fixture_names)
    list(APPEND _dom_generated_outputs
        ${_dom_fixture_gen}/${_name}.g.hpp ${_dom_fixture_gen}/${_name}.hpp
        ${_dom_fixture_gen}/${_name}.cpp)
    list(APPEND _dom_generated_sources ${_dom_fixture_gen}/${_name}.cpp)
    add_custom_command(
        OUTPUT ${_dom_fixture_gen}/${_name}.g.hpp ${_dom_fixture_gen}/${_name}.hpp
               ${_dom_fixture_gen}/${_name}.cpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_dom_fixture_gen}
        COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                --out ${_dom_fixture_gen} --namespace domtsx --salt domtsx
                ${_dom_fixture_src}/${_name}.tsx
        DEPENDS tessera_codegen_cli ${_dom_fixture_src}/${_name}.tsx
        COMMENT "Generating the DOM substitute fixture ${_name}"
        VERBATIM)
endforeach ()

add_library(tessera_dom_tsx_fixtures STATIC ${_dom_generated_sources})
target_include_directories(tessera_dom_tsx_fixtures PUBLIC ${_dom_fixture_gen})
target_link_libraries(tessera_dom_tsx_fixtures PUBLIC
    tessera_scene
    tessera_text_edit
    tessera_animation
    tessera_appfw_storage)
target_compile_features(tessera_dom_tsx_fixtures PUBLIC cxx_std_23)

add_executable(dom_tsx_storage_tests storage_tests.cpp)
target_link_libraries(dom_tsx_storage_tests PRIVATE
    tessera_testing
    tessera_dom_tsx_fixtures
    tessera_appfw_storage)
add_test(NAME dom_tsx_storage COMMAND dom_tsx_storage_tests)

# The persisted records (ADR-154). Each fixture is its own namespace: both declare a `Prefs` record,
# and records live in one types header per namespace.
set(_persist_outputs)
set(_persist_sources)
foreach (_name IN ITEMS Prefs PrefsOld)
    string(TOLOWER ${_name} _lower)
    set(_gen ${CMAKE_CURRENT_BINARY_DIR}/persist/${_name})
    set(_outputs ${_gen}/${_name}.g.hpp ${_gen}/${_name}.hpp ${_gen}/${_name}.cpp
        ${_gen}/${_lower}_types.hpp)
    add_custom_command(
        OUTPUT ${_outputs}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_gen}
        COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                --out ${_gen} --namespace ${_lower} --salt ${_lower}
                ${_dom_fixture_src}/${_name}.tsx
        DEPENDS tessera_codegen_cli ${_dom_fixture_src}/${_name}.tsx
        COMMENT "Generating the persisted record fixture ${_name}"
        VERBATIM)
    list(APPEND _persist_sources ${_gen}/${_name}.cpp)
    list(APPEND _persist_outputs ${_gen})
endforeach ()

# The generated codecs are a committed artifact: a change of the stored form shows in review.
foreach (_file IN ITEMS Prefs.g.hpp prefs_types.hpp)
    add_test(NAME dom_tsx_persist_golden_${_file} COMMAND ${CMAKE_COMMAND} -E compare_files --ignore-eol
        ${CMAKE_CURRENT_BINARY_DIR}/persist/Prefs/${_file}
        ${PROJECT_SOURCE_DIR}/tests/golden/codegen/persist/${_file})
endforeach ()

add_executable(dom_tsx_persist_tests persist_tests.cpp ${_persist_sources})
target_include_directories(dom_tsx_persist_tests PRIVATE ${_persist_outputs})
target_link_libraries(dom_tsx_persist_tests PRIVATE
    tessera_testing
    tessera_scene
    tessera_text_edit
    tessera_animation
    tessera_appfw_storage)
add_test(NAME dom_tsx_persist COMMAND dom_tsx_persist_tests)

add_executable(state_record_codec_tests state_record_codec_tests.cpp)
target_link_libraries(state_record_codec_tests PRIVATE tessera_testing tessera_appfw_storage)
add_test(NAME state_record_codec COMMAND state_record_codec_tests)

add_executable(state_storage_tests state_storage_tests.cpp)
target_link_libraries(state_storage_tests PRIVATE tessera_testing tessera_appfw_storage)
add_test(NAME state_storage COMMAND state_storage_tests)

add_executable(dom_tsx_scroll_tests scroll_tests.cpp)
target_link_libraries(dom_tsx_scroll_tests PRIVATE
    tessera_testing
    tessera_dom_tsx_fixtures
    tessera_behavior)
add_test(NAME dom_tsx_scroll COMMAND dom_tsx_scroll_tests)
