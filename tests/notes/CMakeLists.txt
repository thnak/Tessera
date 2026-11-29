# SPDX-License-Identifier: MIT
#
# The Notes sample's TestApp tests (no window, no Vulkan, no font). Declared here, not under samples/,
# because only tests/ may link tessera_testing (check_isolated.cmake, issue #454). Included from
# samples/notes/CMakeLists.txt, which provides the notes_core target.

add_executable(notes_tests "${PROJECT_SOURCE_DIR}/tests/notes_tests.cpp")
target_link_libraries(notes_tests PRIVATE notes_core tessera_testing)
enable_testing()
add_test(NAME notes_tests COMMAND notes_tests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
