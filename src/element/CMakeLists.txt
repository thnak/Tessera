# SPDX-License-Identifier: MIT

# The custom native element CPU core (issue #1432 slice 1, docs/specs/custom-elements-v1.md):
# CustomElement base, runtime ElementManifest descriptor, typed PropertyBag, compile-time
# ElementRegistry and the ElementHost lifecycle driver. CPU only - no RHI rendering, no scene-node
# integration (later slices). Its own target so the scene-free element types stay scene-free: it
# links the RHI type header (Extent2D/Color are plain data), the boundary Error value and the
# normalized input event type, nothing else.
add_library(tessera_element STATIC
    custom_element.cpp
    element_host.cpp
    event.cpp
    manifest.cpp
    pipeline_desc.cpp
    property_bag.cpp
    property_value.cpp
    registry.cpp
    snapshot.cpp)

target_include_directories(tessera_element PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_element PUBLIC cxx_std_23)

target_link_libraries(tessera_element PUBLIC
    tessera_boundary
    tessera_input
    tessera_rhi
    tessera_runtime)

# ADR-028 section 11.5: the test-command hook is compiled in only for debug/headless builds; the
# definition is PUBLIC so every translation unit of a binary sees the same vtable.
if (TESSERA_ENABLE_ELEMENT_TEST_HOOKS)
    target_compile_definitions(tessera_element PUBLIC TESSERA_ENABLE_ELEMENT_TEST_HOOKS=1)
else ()
    target_compile_definitions(tessera_element PUBLIC TESSERA_ENABLE_ELEMENT_TEST_HOOKS=0)
endif ()

if (TESSERA_BUILD_TESTS)
    enable_testing()

    # A copy with the test hooks compiled out (issue #1432 release gating): proves that a build with
    # TESSERA_ENABLE_ELEMENT_TEST_HOOKS=OFF still compiles element subclasses without the virtual
    # hook and answers test_command with TESSERA_ELEMENT_TEST_HOOKS_DISABLED. Same sources by
    # design (scripts/duplicate_sources_allow.txt).
    add_library(tessera_element_hooks_off STATIC
        custom_element.cpp
        element_host.cpp
        event.cpp
        manifest.cpp
        pipeline_desc.cpp
        property_bag.cpp
        property_value.cpp
        registry.cpp
        snapshot.cpp)
    target_include_directories(tessera_element_hooks_off PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(tessera_element_hooks_off PUBLIC cxx_std_23)
    target_link_libraries(tessera_element_hooks_off PUBLIC
        tessera_boundary
        tessera_input
        tessera_rhi
        tessera_runtime)
    target_compile_definitions(tessera_element_hooks_off PUBLIC TESSERA_ENABLE_ELEMENT_TEST_HOOKS=0)
    # Custom native element CPU core (issue #1432 slice 1): registry, manifest validation,
    # property bags, host lifecycle order/failure rules, park, snapshots, test commands, event
    # recording and FakeContext determinism. Recording test doubles; no GPU, no window.
    add_executable(custom_element_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_tests.cpp)
    target_include_directories(custom_element_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_tests PRIVATE tessera_element tessera_runtime)
    add_test(NAME custom_element COMMAND custom_element_tests)

    # The element manifest's rhi::PipelineDesc mapping (issue #1137): the resolved add-on shader
    # and the pipeline state strings, without a device.
    add_executable(custom_element_pipeline_desc_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_pipeline_desc_tests.cpp)
    target_include_directories(custom_element_pipeline_desc_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_pipeline_desc_tests PRIVATE tessera_element)
    add_test(NAME custom_element_pipeline_desc COMMAND custom_element_pipeline_desc_tests)

    # Host half (split at the source-size limit): lifecycle order/failure rules, park,
    # snapshots, test commands, event recording. FakeContext determinism + semantics
    # defaults live in custom_element_host_context_tests.cpp (same doubles).
    add_executable(custom_element_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_host_tests.cpp)
    target_include_directories(custom_element_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_host_tests PRIVATE tessera_element tessera_runtime)
    add_test(NAME custom_element_host COMMAND custom_element_host_tests)
    add_executable(custom_element_host_context_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_host_context_tests.cpp)
    target_include_directories(custom_element_host_context_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_host_context_tests PRIVATE
        tessera_element tessera_runtime)
    add_test(NAME custom_element_host_context COMMAND custom_element_host_context_tests)

    # Release gating: the same core built with on_test_command compiled out.
    add_executable(custom_element_test_hooks_off_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/custom_element_test_hooks_off_tests.cpp)
    target_include_directories(custom_element_test_hooks_off_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(custom_element_test_hooks_off_tests PRIVATE
        tessera_element_hooks_off tessera_runtime)
    add_test(NAME custom_element_test_hooks_off
        COMMAND custom_element_test_hooks_off_tests)
endif()
