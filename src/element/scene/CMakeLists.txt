# SPDX-License-Identifier: MIT

# The scene bridge of the custom-element core (issue #1432 slice 2): ElementSceneHost gives one
# ElementHost a scene-node home (register/update/resize/detach driven from node facts), mirroring
# tessera_canvas's CanvasHost. Its own target so tessera_element stays scene-free: this one links
# the scene (Node, dirty) and the element core, nothing else - no renderer, no input routing
# (slice 3), no semantics wiring (slice 4).
add_library(tessera_element_scene STATIC element_scene_host.cpp)

target_include_directories(tessera_element_scene PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_element_scene PUBLIC cxx_std_23)

target_link_libraries(tessera_element_scene PUBLIC tessera_element tessera_scene)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # Scene bridge (issue #1432 slice 2): attach/update/resize/keyed re-attach/detach-exactly-
    # once/park/disabled/lookup over real nodes. Recording element double, ManualClock via
    # FakeContext, no GPU, no window.
    add_executable(custom_element_scene_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_scene_tests.cpp)
    target_include_directories(custom_element_scene_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_scene_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_scene COMMAND custom_element_scene_tests)

    # Independence/snapshot half (split at the source-size limit): concurrent nodes, the
    # per-node snapshot surface, and initial-props delivery on register.
    add_executable(custom_element_scene_error_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_scene_error_tests.cpp)
    target_include_directories(custom_element_scene_error_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_scene_error_tests PRIVATE
        tessera_element_scene tessera_element tessera_runtime)
    add_test(NAME custom_element_scene_error COMMAND custom_element_scene_error_tests)
endif()
