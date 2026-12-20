# SPDX-License-Identifier: MIT
#
# Add-on WGSL registration (ADR-082 slice 4 follow-up, issue #1137): the generated shader header
# embeds `sources.webgpu` and `register_wgsl_shaders` adds each program to a
# `webgpu::ShaderRegistry`. The header is produced by the real codegen CLI over a fixture add-on,
# so this proves the emitted table, not a hand-written copy. Host-only: codegen cannot run while
# cross-compiling.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli)
    return()
endif ()

set(_wgsl_fixture_dir ${PROJECT_SOURCE_DIR}/tests/fixtures/add_ons/wgsl)
set(_wgsl_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB_RECURSE _wgsl_fixture_files CONFIGURE_DEPENDS "${_wgsl_fixture_dir}/*")

# The generated header includes the glslc output for the Vulkan sources. This test asserts the
# WGSL half, so one SPIR-V magic word per source stands in; the header only needs the files to
# exist to compile.
file(MAKE_DIRECTORY ${_wgsl_gen}/add_on_shaders/acme.glow)
file(WRITE ${_wgsl_gen}/add_on_shaders/acme.glow/glow.vert.spv.inc "{0x07230203u}")
file(WRITE ${_wgsl_gen}/add_on_shaders/acme.glow/glow.frag.spv.inc "{0x07230203u}")

add_custom_command(
    OUTPUT ${_wgsl_gen}/wgsl_fixture_add_on_shaders.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_wgsl_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_wgsl_gen} --namespace wgsl_fixture
            --root ${_wgsl_fixture_dir} ${_wgsl_fixture_dir}/ui/App.tsx
    DEPENDS tessera_codegen_cli ${_wgsl_fixture_files}
    COMMENT "Generating the add-on WGSL fixture"
    VERBATIM)
add_custom_target(add_on_wgsl_codegen DEPENDS ${_wgsl_gen}/wgsl_fixture_add_on_shaders.hpp)

tessera_add_test_executable(add_on_wgsl_tests TEST add_on_wgsl
    SOURCES add_on_wgsl_tests.cpp
    LIBS tessera_webgpu_mapping
    INCLUDES ${_wgsl_gen}
    FEATURES cxx_std_23)
add_dependencies(add_on_wgsl_tests add_on_wgsl_codegen)
