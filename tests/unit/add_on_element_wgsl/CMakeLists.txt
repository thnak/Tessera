# SPDX-License-Identifier: MIT
#
# Custom-element shader references resolved on the WebGPU lane (issue #1137): the real codegen CLI
# runs over the native golden's add-on fixture, so the generated `elements.g.cpp` carries the
# element's resolved `shader_pipeline` (id, SPIR-V for Vulkan, embedded WGSL module and entry
# points for WebGPU). The test compiles that generated registry and the generated shader header and
# resolves the pipeline descriptor's `shader_id` through `webgpu::ShaderRegistry`, the table a
# WebGPU device's pipeline creation consults. Host-only: codegen cannot run while cross-compiling,
# and the mapping library is host-buildable by design.
#
# The fixture's GLSL is not compiled here: one SPIR-V magic word per source stands in, because this
# test asserts the WebGPU half (the native half is pinned by the lavapipe golden). The WGSL module
# is embedded by the codegen CLI and is the real fixture source.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_el_fixture ${PROJECT_SOURCE_DIR}/tests/fixtures/add_ons/shader)
set(_el_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB_RECURSE _el_fixture_files CONFIGURE_DEPENDS "${_el_fixture}/*")

file(MAKE_DIRECTORY ${_el_gen}/add_on_shaders/acme.uvgradient)
file(WRITE ${_el_gen}/add_on_shaders/acme.uvgradient/uvquad.vert.spv.inc "{0x07230203u}")
file(WRITE ${_el_gen}/add_on_shaders/acme.uvgradient/uvquad.frag.spv.inc "{0x07230203u}")

add_custom_command(
    OUTPUT ${_el_gen}/elements.g.cpp ${_el_gen}/element_wgsl_add_on_shaders.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_el_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_el_gen} --namespace element_wgsl
            --root ${_el_fixture} ${_el_fixture}/ui/App.tsx
    DEPENDS tessera_codegen_cli ${_el_fixture_files}
    COMMENT "Generating the element WGSL mapping fixture"
    VERBATIM)
add_custom_target(add_on_element_wgsl_codegen DEPENDS ${_el_gen}/elements.g.cpp)

# `elements.g.cpp` includes the fixture element's source (`ui/elements/UVQuad.cpp`) relative to
# the add-on package root, exactly as the native golden's target does.
tessera_add_test_executable(add_on_element_wgsl_tests TEST add_on_element_wgsl
    SOURCES add_on_element_wgsl_tests.cpp ${_el_gen}/elements.g.cpp
    LIBS tessera_webgpu_mapping tessera_element
    INCLUDES ${_el_gen} ${_el_fixture}/packages/quad
    FEATURES cxx_std_23)
add_dependencies(add_on_element_wgsl_tests add_on_element_wgsl_codegen)
