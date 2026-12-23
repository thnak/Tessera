# SPDX-License-Identifier: MIT

# memory_sizes_probe (issue #13): the one place that prints every budgeted memory quantity as
# `name=value` for scripts/check_memory_budget.py.
#
# Two CTest entries, because they answer different questions and belong to different runners:
#
# * `memory_sizes` runs the probe itself. It needs nothing but the binary, so it is cheap and it
#   catches a probe that stops building, crashes, or stops printing a row -- the failure mode that
#   would otherwise make the Python gate report a missing measurement on every lane.
# * `memory_budget` runs `scripts/check_memory_budget.py --check --sizes-only` against the committed
#   budget. It is registered here, not in scripts/gates.py, for the same reason the preview budget
#   runs in `pages.yml` rather than in the aggregator: the aggregator's release-gates job has no
#   build tree (it is a checkout, a clang-format install and `python scripts/gates.py`), so a gate
#   that needs a compiled probe cannot live there. A lane that builds also tests; `--sizes-only`
#   keeps it to the deterministic rows, so it does not gate on resident memory.
#
# No GPU, no window, no font, no clock.
add_executable(memory_sizes_probe
    memory_sizes_probe.cpp)

target_link_libraries(memory_sizes_probe PRIVATE
    tessera_diagnostics
    tessera_input
    tessera_scene
    tessera_style_properties)

target_compile_features(memory_sizes_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(memory_sizes_probe)

# The build configuration, so the gate can tell a Release measurement from a Debug one. It matters:
# a checked-STL Debug build has a different sizeof(Node) (320 vs 312 on MSVC), a larger PaintData
# and one extra proxy allocation per vector, so a Debug number is a *different claim* from the
# committed Release budget. The gate records one configuration and enforces only against it rather
# than silently comparing two different builds. `$<CONFIG>` is the build type on a single-config
# generator and the active configuration on a multi-config one.
target_compile_definitions(memory_sizes_probe PRIVATE
    TESSERA_MEMORY_PROBE_CONFIG="$<CONFIG>")

# The node count and idle cycle count are the same defaults the memory goldens use
# (tests/golden/memory/steady_state.txt), passed explicitly so a bare invocation of the binary from
# a build tree measures the same tree the gate does.
add_test(
    NAME memory_sizes
    COMMAND memory_sizes_probe --nodes 20000 --idle-cycles 300)

# `find_package(Python3)` is called in tests/gpu and tests/gpu/backends, and a find_package result is
# directory-scoped: `Python3_EXECUTABLE` set there is not visible here. Call it again (idempotent, the
# cache holds it) rather than depending on subdirectory ordering.
if (TESSERA_BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter)
endif()

# The budget pins the exact sizeof of three hot types (computed style, paint data, paint slot) as
# measured with MSVC and libstdc++. Apple builds against libc++, whose standard types are smaller, so
# those rows measure 16 bytes lower there and the two-sided ratchet reports a stale budget. That is an
# ABI difference, not a regression, and one budget cannot hold two ABIs; the Apple lanes still run the
# `memory_sizes` probe above, so a probe that stops building or printing is still caught.
if (Python3_EXECUTABLE AND NOT APPLE)
    add_test(
        NAME memory_budget
        COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/scripts/check_memory_budget.py"
            --check
            --sizes-only
            --skip-other-config
            --build-dir "${PROJECT_BINARY_DIR}")
    # The budget is recorded from a Release build, and the gate itself refuses to compare across
    # configurations (sizeof and allocation counts differ); `--skip-other-config` turns that refusal
    # into exit 77, a CTest skip, so a Debug (dev preset) run is green. The sanitizer presets are
    # RelWithDebInfo with instrumentation, so they exclude the label (CMakePresets.json) rather than
    # re-record a budget that would then be wrong for the gating lanes.
    set_tests_properties(memory_budget PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)
elseif (NOT APPLE)
    # A missing interpreter is reported, not silently skipped: a gate that does not run is worse
    # than a gate that fails.
    message(WARNING "Python3 not found: the `memory_budget` CTest is not registered")
endif()

# gpu_memory_probe (issue #703): the GPU half of the memory budget. Separate from
# memory_sizes_probe because that one deliberately links no RHI target, so it runs on every lane;
# this one needs a real rhi::Device. The category bytes it prints are our own accounting (extent x
# texel size, buffer size), not the driver's block sizes, so lavapipe and a real GPU agree and the
# row can be ratcheted.
add_executable(gpu_memory_probe
    gpu_memory_probe.cpp)

target_link_libraries(gpu_memory_probe PRIVATE tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(gpu_memory_probe PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(gpu_memory_probe PRIVATE TESSERA_PROBE_HAS_VULKAN)
endif()

target_compile_features(gpu_memory_probe PRIVATE cxx_std_23)

# The probe itself, so a probe that stops building or printing is caught on every lane that builds.
add_test(NAME gpu_memory_sizes COMMAND gpu_memory_probe --backend null)

# cache_probe (issue #706): measures whether the shaped-run and pipeline caches the memory-model
# audit could not find are actually needed. A measurement tool, not a CTest entry: it asserts
# nothing until the numbers have been read and the decision recorded.
add_executable(cache_probe
    cache_probe.cpp)

target_link_libraries(cache_probe PRIVATE tessera_text)
target_compile_features(cache_probe PRIVATE cxx_std_23)

# frame_alloc_probe (issue #701, step 1): allocations per steady-state frame. A measurement tool, not a
# CTest entry: it asserts nothing until the numbers have been read and a bound has been decided.
add_executable(frame_alloc_probe
    frame_alloc_probe.cpp)

target_link_libraries(frame_alloc_probe PRIVATE
    tessera_app
    tessera_runtime)

target_compile_features(frame_alloc_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(frame_alloc_probe)

# `--sites` resolves an allocation's return address to a symbol with `dladdr`, which needs the
# executable's own symbols in the dynamic table. On Windows DbgHelp reads the PDB instead.
if (UNIX AND NOT APPLE)
    target_link_options(frame_alloc_probe PRIVATE -rdynamic)
elseif (APPLE)
    target_link_options(frame_alloc_probe PRIVATE -Wl,-export_dynamic)
elseif (MSVC)
    # DbgHelp names a frame from the PDB; a Release link has none unless asked. Public symbols are
    # enough for function names, and the probe is a tool, so the PDB costs nothing that matters.
    target_link_options(frame_alloc_probe PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

# alloc_per_frame (issue #701, step 4): the same measurement as the probe, with a bound attached.
# Three scenes (card grid, scrolling list, animated), each asserting that an idle frame allocates
# zero and that a change frame stays at or below its recorded budget. The budgets are the numbers
# measured when the test landed; `scripts/check_alloc_budget.py --update` lowers them, never raises.
add_executable(alloc_per_frame_tests
    alloc_per_frame_tests.cpp)

target_link_libraries(alloc_per_frame_tests PRIVATE
    tessera_app
    tessera_runtime)

target_compile_features(alloc_per_frame_tests PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(alloc_per_frame_tests)

add_test(NAME alloc_per_frame COMMAND alloc_per_frame_tests)

# `alloc_per_frame_tests --sites <scene> <action>` names the call chains of one row; see the probe's
# note above for why each platform needs what it needs.
if (UNIX AND NOT APPLE)
    target_link_options(alloc_per_frame_tests PRIVATE -rdynamic)
elseif (MSVC)
    target_link_options(alloc_per_frame_tests PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

# The ratchet over those numbers (issue #701 step 4). Registered here rather than in
# `scripts/gates.py` for the same reason `memory_budget` is: the aggregator's release-gates job has
# no build tree, so a gate that needs a compiled binary cannot live there. A lane that builds also
# tests.
if (Python3_EXECUTABLE AND NOT APPLE)
    add_test(
        NAME alloc_budget
        COMMAND "${Python3_EXECUTABLE}" -B
            "${PROJECT_SOURCE_DIR}/scripts/check_alloc_budget.py"
            --check
            --build-dir "${PROJECT_BINARY_DIR}")
    # The budget is recorded from a Release build, and the gate refuses to compare across
    # configurations, so this runs only where the numbers were measured.
    set_tests_properties(alloc_budget PROPERTIES LABELS uninstrumented_baseline)
endif()

# The per-node byte ledger (docs/design/node-footprint.md): sizeof of every record a scene node owns,
# one `name=value` line each. It includes the layout engine's private retained-tree header, so it
# builds only where `tessera_layout` is a target. A CTest entry keeps it building; the numbers are
# read by hand or by a script, and the hot types' budgets live in memory_sizes_probe.
add_executable(node_ledger_probe
    node_ledger_probe.cpp)

target_include_directories(node_ledger_probe PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/layout)

target_link_libraries(node_ledger_probe PRIVATE
    tessera_layout
    tessera_scene)

target_compile_features(node_ledger_probe PRIVATE cxx_std_23)

add_test(NAME node_ledger COMMAND node_ledger_probe)

# The hook cost ledger (issue #1559, docs/design/hook-cost-ledger.md): the size of the generated
# component base and the allocations of one build() for a component with no hook and for one hook
# each, from the headers tessera_codegen_cli writes from tests/fixtures/hook_cost/*.tsx. The CLI runs
# on the host at build time, so a cross-compiling build skips it (same rule as the compiler demo).
# `scripts/check_hook_cost.py --check` compares the probe with tests/golden/perf/hook_cost.json.
if (TARGET tessera_codegen_cli AND NOT CMAKE_CROSSCOMPILING)
    set(_hook_cost_fixtures ${PROJECT_SOURCE_DIR}/tests/fixtures/hook_cost)
    set(_hook_cost_dir ${CMAKE_CURRENT_BINARY_DIR}/hook_cost)
    set(_hook_cost_headers)
    foreach(_hook_cost_name Plain StateInt StateString StateBool Ref Animated Id)
        add_custom_command(
            OUTPUT ${_hook_cost_dir}/${_hook_cost_name}.g.hpp
            COMMAND ${CMAKE_COMMAND} -E make_directory ${_hook_cost_dir}
            COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                    --out ${_hook_cost_dir} --namespace hook_cost
                    ${_hook_cost_fixtures}/${_hook_cost_name}.tsx
            DEPENDS tessera_codegen_cli ${_hook_cost_fixtures}/${_hook_cost_name}.tsx
            COMMENT "Generating the hook cost probe component ${_hook_cost_name}"
            VERBATIM)
        list(APPEND _hook_cost_headers ${_hook_cost_dir}/${_hook_cost_name}.g.hpp)
    endforeach()

    add_executable(hook_cost_probe
        hook_cost_probe.cpp
        ${_hook_cost_headers})
    target_include_directories(hook_cost_probe PRIVATE ${_hook_cost_dir})
    target_link_libraries(hook_cost_probe PRIVATE tessera_scene tessera_animation tessera_style_stylesheet)
    target_compile_features(hook_cost_probe PRIVATE cxx_std_23)
    tessera_allow_allocator_override(hook_cost_probe)

    if (Python3_EXECUTABLE AND NOT APPLE)
        # The coverage half needs no build; the comparison half needs the probe. Both are one test so
        # a lane that builds runs both. Sizes differ by standard library, so Apple (libc++) is out, as
        # for memory_budget above, and the sanitizer presets exclude the label.
        add_test(
            NAME hook_cost
            COMMAND "${Python3_EXECUTABLE}" -B
                "${PROJECT_SOURCE_DIR}/scripts/check_hook_cost.py"
                --check
                --build-dir "${PROJECT_BINARY_DIR}")
        set_tests_properties(hook_cost PROPERTIES LABELS uninstrumented_baseline)
    endif()
endif()

# Engine link audit (issue #1559, docs/design/hook-cost-ledger.md section 4): the symbol tables of
# a no-hook generated component linked against the scene engine only, and of a one-behavior
# component linked against the scene and behavior engines. `scripts/check_hook_link.py` asserts the
# no-hook binary links no behavior symbol and the press binary links only press_feedback, not the
# other behavior translation units or the name registry. The CLI runs on the host, so a
# cross-compiling build skips it, as hook_cost_probe does.
if (TARGET tessera_codegen_cli AND NOT CMAKE_CROSSCOMPILING)
    set(_hook_link_fixtures ${PROJECT_SOURCE_DIR}/tests/fixtures/hook_link)
    set(_hook_link_dir ${CMAKE_CURRENT_BINARY_DIR}/hook_link)
    set(_hook_link_headers)
    foreach(_hook_link_name Plain Press)
        add_custom_command(
            OUTPUT ${_hook_link_dir}/${_hook_link_name}.g.hpp
            COMMAND ${CMAKE_COMMAND} -E make_directory ${_hook_link_dir}
            COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                    --out ${_hook_link_dir} --namespace hook_link
                    ${_hook_link_fixtures}/${_hook_link_name}.tsx
            DEPENDS tessera_codegen_cli ${_hook_link_fixtures}/${_hook_link_name}.tsx
            COMMENT "Generating the hook link probe component ${_hook_link_name}"
            VERBATIM)
        list(APPEND _hook_link_headers ${_hook_link_dir}/${_hook_link_name}.g.hpp)
    endforeach()

    add_executable(hook_link_plain_probe hook_link_probe_plain.cpp ${_hook_link_headers})
    target_include_directories(hook_link_plain_probe PRIVATE ${_hook_link_dir})
    target_link_libraries(hook_link_plain_probe PRIVATE tessera_scene)
    target_compile_features(hook_link_plain_probe PRIVATE cxx_std_23)

    add_executable(hook_link_press_probe hook_link_probe_press.cpp ${_hook_link_headers})
    target_include_directories(hook_link_press_probe PRIVATE ${_hook_link_dir})
    target_link_libraries(hook_link_press_probe PRIVATE tessera_scene tessera_behavior)
    target_compile_features(hook_link_press_probe PRIVATE cxx_std_23)

    # App level (issue #1559 step 2): the same no-hook component inside a real `AppHost`, linked
    # against the archives a window app links, including the behavior engine and the app framework's
    # net/query module. Static archives only yield a referenced object, so this binary proves no
    # static registrar or registry reference drags in an engine object for a hook no component uses.
    add_executable(hook_link_app_probe hook_link_probe_app.cpp ${_hook_link_headers})
    target_include_directories(hook_link_app_probe PRIVATE ${_hook_link_dir})
    target_link_libraries(hook_link_app_probe PRIVATE
        tessera_app
        tessera_scene
        tessera_style_stylesheet
        tessera_behavior
        tessera_animation
        tessera_appfw_core
        tessera_appfw_net)
    target_compile_features(hook_link_app_probe PRIVATE cxx_std_23)
    if (UNIX AND NOT APPLE AND CMAKE_NM)
        # The map names the archive members the link actually extracted, so a violation reports the
        # object file. GNU ld, gold, lld and mold all accept the GNU `-Map=` spelling. The press
        # probe's map is the positive control: the audit must see exactly press_feedback there.
        set(_hook_link_map ${CMAKE_CURRENT_BINARY_DIR}/hook_link_app.map)
        target_link_options(hook_link_app_probe PRIVATE "LINKER:-Map=${_hook_link_map}")
        set(_hook_link_press_map ${CMAKE_CURRENT_BINARY_DIR}/hook_link_press.map)
        target_link_options(hook_link_press_probe PRIVATE "LINKER:-Map=${_hook_link_press_map}")
    endif()

    if (Python3_EXECUTABLE AND UNIX AND NOT APPLE AND CMAKE_NM)
        add_test(
            NAME hook_link
            COMMAND "${Python3_EXECUTABLE}" -B
                "${PROJECT_SOURCE_DIR}/scripts/check_hook_link.py"
                --check
                --build-dir "${PROJECT_BINARY_DIR}"
                --nm "${CMAKE_NM}"
                --map "${CMAKE_CURRENT_BINARY_DIR}/hook_link_app.map"
                --press-map "${CMAKE_CURRENT_BINARY_DIR}/hook_link_press.map")
        set_tests_properties(hook_link PROPERTIES LABELS uninstrumented_baseline)
    endif()
endif()

# list_churn_probe (Campaign Phase 1, audit P2/issue #1450): the allocation cost of one keyed-list
# sync at 1 000/10 000 rows on four shapes (no-op, park-restore, fresh-restore, one-changed). The
# reconciled counts are deterministic and asserted in the probe; the wall times are trend-only and
# never gated. A Debug build is a different claim, so the entry skips there (exit 77) -- the
# cpu_benchmark rule, copied exactly.
add_executable(list_churn_probe
    list_churn_probe.cpp)

target_link_libraries(list_churn_probe PRIVATE
    tessera_scene)

target_compile_features(list_churn_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(list_churn_probe)

add_test(NAME list_churn COMMAND list_churn_probe)
set_tests_properties(list_churn PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)

# cold_path_probe (Campaign Phase 2): the cold-path fences -- first presented frame, structural
# churn, theme switch and cache-cold paint on the 12k frame_alloc scene. Deterministic rows
# (alloc/byte counts, ui::perf deltas, paint-cache misses) are exact per binary and gated against
# tests/golden/perf/cold_path_budget.json, which the probe reads (no second copy in the binary,
# the cpu_benchmark rule); the ms (thread CPU time on Linux) are trend-only. A Debug build is a
# different claim, so the entry skips there (exit 77) -- copied exactly from cpu_benchmark.
add_executable(cold_path_probe
    cold_path_probe.cpp)

target_link_libraries(cold_path_probe PRIVATE
    tessera_app
    tessera_runtime)

target_compile_features(cold_path_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(cold_path_probe)

add_test(
    NAME cold_path
    COMMAND cold_path_probe
        ${PROJECT_SOURCE_DIR}/tests/golden/perf/cold_path_budget.json)
set_tests_properties(cold_path PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)
