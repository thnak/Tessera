# SPDX-License-Identifier: MIT
#
# The generative-UI spike (ADR-122, issue #1566; docs/design/genui-spike.md): TSX held in a string
# parsed, analysed, lowered and evaluated into a scene tree inside the host process, with the
# compile and state caches and the service channel the ADR proposes. Phase 0 PoC rules: the library
# is a prototype, the tests are deterministic (no wall clock, no network), and the benchmark is a
# separate executable that is never registered with ctest.

# Debug-build hot reload (ADR-140 section 7, issue #1801) is compiled only when
# TESSERA_GENUI_HOT_RELOAD is defined. Debug configurations define it; the option is a test hook for
# a single-config Release build (the release preset leaves it off, so release artifacts contain no
# hot-reload code).
option(TESSERA_GENUI_HOT_RELOAD "Build the debug-only hot reload path in any configuration" OFF)

# The app-facing name is `tessera_genui` (issue #1566, ADR-122): the whole sandbox is an opt-in
# static library, so an app that does not use `GenUi` pays none of the front end's size. The
# spike-era target name stays an alias for the tests and benchmarks below.
add_library(tessera_genui STATIC
    genui_cache.cpp
    genui_component.cpp
    genui_css.cpp
    genui_effects.cpp
    genui_compile.cpp
    genui_hot_reload.cpp
    genui_instance.cpp
    genui_package_fs.cpp
    genui_policy.cpp
    genui_registry.cpp
    genui_service.cpp
    genui_sources.cpp
    genui_trust.cpp)
add_library(tessera_genui_spike ALIAS tessera_genui)
target_include_directories(tessera_genui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include)
target_compile_definitions(tessera_genui PUBLIC
    $<$<OR:$<CONFIG:Debug>,$<BOOL:${TESSERA_GENUI_HOT_RELOAD}>>:TESSERA_GENUI_HOT_RELOAD>)
target_link_libraries(tessera_genui PUBLIC
    tessera_message_format
    tessera_harness
    tessera_scene_preview
    tessera_jsx_frontend
    tessera_react_rules
    tessera_services_types
    tessera_lowering
    tessera_ir_ids
    tessera_ir_eval)

# Test and benchmark inputs read from this checkout. The source-tree paths live here and nowhere
# else: an app links `tessera_genui` alone, so its binary neither names nor reads the build machine's
# directories; it passes package sources through `GenUi::Options::package_sources`.
add_library(tessera_genui_fixtures STATIC genui_fixtures.cpp)
target_compile_definitions(tessera_genui_fixtures PUBLIC
    TESSERA_GENUI_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    TESSERA_GENUI_PACKAGE_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui"
    TESSERA_GENUI_EXPECTED_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tessera_genui_fixtures PUBLIC tessera_genui)

add_executable(genui_spike_bench bench_main.cpp)
target_link_libraries(genui_spike_bench PRIVATE tessera_genui_fixtures)

# ADR-140 section 5 (#1802): the evaluator benchmark and the 120 Hz frame-budget threshold. A
# measurement executable, never registered with ctest; the counting operator new measures heap
# allocations per update and per handler.
add_executable(genui_eval_bench eval_bench.cpp)
target_link_libraries(genui_eval_bench PRIVATE tessera_genui_fixtures)
target_compile_features(genui_eval_bench PRIVATE cxx_std_23)
tessera_allow_allocator_override(genui_eval_bench)

# Size fixtures (docs/design/genui-spike.md section 4): a runtime-only baseline, baseline plus the front
# end, and baseline plus everything. Measurement targets: build them with -ffunction-sections
# -fdata-sections and --gc-sections (the size build of the note) and compare the stripped binaries.
add_executable(genui_size_base size/size_base.cpp)
target_link_libraries(genui_size_base PRIVATE tessera_layout tessera_style_stylesheet tessera_scene tessera_automation_scene)
add_executable(genui_size_compile size/size_compile.cpp)
target_link_libraries(genui_size_compile PRIVATE tessera_genui_fixtures tessera_layout tessera_style_stylesheet tessera_scene
    tessera_automation_scene)
add_executable(genui_size_full size/size_full.cpp)
target_link_libraries(genui_size_full PRIVATE tessera_genui_fixtures tessera_layout tessera_scene
    tessera_automation_scene)

if (TESSERA_BUILD_TESTS)
    foreach (_name IN ITEMS genui_spike genui_spike_corpus genui_spike_limits genui_spike_coverage genui_spike_gaps genui_spike_service genui_spike_effects genui_spike_css genui_spike_registry genui_spike_trust genui_spike_hot_reload)
        add_executable(${_name}_tests ${PROJECT_SOURCE_DIR}/tests/unit/${_name}_tests.cpp)
        target_link_libraries(${_name}_tests PRIVATE tessera_genui_fixtures)
        add_test(NAME ${_name} COMMAND ${_name}_tests)
    endforeach ()
endif ()
