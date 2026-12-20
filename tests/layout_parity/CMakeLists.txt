# SPDX-License-Identifier: MIT

# Layout parity corpus (ADR-143 slice 1, docs/design/layout-parity-corpus.md): deterministic layout
# cases, engine-neutral edit scripts and work baselines recorded from the current engine, and the
# harness that later slices run against the snapshots. Test-only; it touches no
# engine file. The support code is one library so every later test executable links it instead of
# listing the sources again (scripts/check_duplicate_sources.py).

add_library(tessera_layout_parity STATIC
    corpus_block_text.cpp
    corpus_contents_absolute.cpp
    corpus_flex.cpp
    corpus_flex_more.cpp
    corpus_grid.cpp
    corpus_grid_lanes.cpp
    corpus_retained.cpp
    corpus_table.cpp
    edit_script.cpp
    parity_baseline.cpp
    parity_builders.cpp
    parity_corpus.cpp
    parity_driver.cpp
    parity_format.cpp
    parity_run.cpp
    parity_scenarios.cpp
    parity_snapshot.cpp)
target_include_directories(tessera_layout_parity PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(tessera_layout_parity PUBLIC tessera_layout tessera_text)
target_compile_features(tessera_layout_parity PUBLIC cxx_std_23)

set(TESSERA_LAYOUT_PARITY_FONT
    "${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")

tessera_add_test_executable(layout_parity_tests TEST layout_parity
    SOURCES layout_parity_tests.cpp
    LIBS tessera_style_assign tessera_layout_parity tessera_layout tessera_text
    TEST_TAIL
        --snapshots "${PROJECT_SOURCE_DIR}/tests/golden/layout"
        --baseline "${PROJECT_SOURCE_DIR}/tests/golden/perf/layout_parity_baseline.txt"
        --font "${TESSERA_LAYOUT_PARITY_FONT}"
        # ADR-143 delta D2 (an absolute grid child is out of flow) changes this case; the owner
        # decides the delta, so the gate compares the committed oracle without it.
        --skip "absolute_child_D2")

# ADR-143 slices 3-6: the formatting-context engine run against the same corpus snapshots and
# edit sequences. --groups selects the groups the slice implements.
tessera_add_test_executable(layout_context_parity_tests TEST layout_context_parity
    SOURCES layout_context_parity_tests.cpp
    LIBS tessera_style_assign tessera_layout_parity tessera_layout tessera_text
    TEST_TAIL
        --snapshots "${PROJECT_SOURCE_DIR}/tests/golden/layout"
        --font "${TESSERA_LAYOUT_PARITY_FONT}"
        --groups "flex,flex_more,block_text,grid,grid_lanes"
        # ADR-143 delta D2 (an absolute grid child is out of flow) changes this case; the owner
        # decides the delta, so the parity gate compares the committed oracle without it.
        --skip "absolute_child_D2"
)
target_include_directories(layout_context_parity_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/layout)

# ADR-143 slice 6: the table group of the corpus through the formatting-context engine, compared
# with the committed snapshot by node id (the context box walk is pre-order; the old engine's
# emission order is rows before cells). The table node's wrapper box is skipped for the caption
# cases; see the test's header.
tessera_add_test_executable(layout_context_table_parity_tests TEST layout_context_table_parity
    SOURCES layout_context_table_parity_tests.cpp
    LIBS tessera_style_assign tessera_layout_parity tessera_layout tessera_text
    TEST_TAIL
        --snapshots "${PROJECT_SOURCE_DIR}/tests/golden/layout"
        --font "${TESSERA_LAYOUT_PARITY_FONT}")
target_include_directories(layout_context_table_parity_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/layout)
