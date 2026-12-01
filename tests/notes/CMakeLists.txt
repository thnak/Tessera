# SPDX-License-Identifier: MIT
#
# The Notes sample's tests (no window, no Vulkan, no font). Declared here, not under samples/, because
# only tests/ may link tessera_testing (check_isolated.cmake, issue #454). Included from
# samples/notes/CMakeLists.txt, which provides the notes_core target.
#
#   notes_model_tests    the pure parts: model, markdown, JSON transfer, history, prefs format, seed
#   notes_app_tests      the TestApp flows: editor, list, notebooks, search, trash
#   notes_screens_tests  big libraries, settings, catalogs, accessible names, narrow windows
#   notes_persist_tests  Storage: restart, save state, export and import

foreach (name notes_model_tests notes_app_tests notes_screens_tests notes_persist_tests)
    add_executable(${name} "${PROJECT_SOURCE_DIR}/tests/${name}.cpp")
    target_link_libraries(${name} PRIVATE notes_core tessera_testing)
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/tests")
    add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endforeach ()
