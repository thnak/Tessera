# SPDX-License-Identifier: MIT

# Tests for `tessera_virtual`; the slice registers its own executables and ctest names here so
# parallel slices never edit `tests/unit/CMakeLists.txt` at the same time.

tessera_add_test_executable(virtual_geometry_tests TEST virtual_geometry
    SOURCES virtual_geometry_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(virtual_geometry_scan_tests TEST virtual_geometry_scan
    SOURCES virtual_geometry_scan_tests.cpp
    LIBS tessera_virtual)

add_executable(virtual_allocation_tests
    virtual_allocation_tests.cpp)

target_link_libraries(virtual_allocation_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_allocation_tests)

add_test(NAME virtual_allocations COMMAND virtual_allocation_tests)

tessera_add_test_executable(virtual_anchor_tests TEST virtual_anchor
    SOURCES virtual_anchor_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(virtual_state_tests TEST virtual_state
    SOURCES virtual_state_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(virtual_data_source_tests TEST virtual_data_source
    SOURCES virtual_data_source_tests.cpp
    LIBS tessera_virtual tessera_scene)

tessera_add_test_executable(virtual_key_index_tests TEST virtual_key_index
    SOURCES virtual_key_index_tests.cpp
    LIBS tessera_virtual)

add_executable(virtual_pool_tests
    virtual_pool_tests.cpp)

target_link_libraries(virtual_pool_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_pool_tests)

add_test(NAME virtual_pool COMMAND virtual_pool_tests)

tessera_add_test_executable(virtual_range_tests TEST virtual_range
    SOURCES virtual_range_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(virtual_range_measure_tests TEST virtual_range_measure
    SOURCES virtual_range_measure_tests.cpp
    LIBS tessera_virtual)

add_executable(virtual_churn_tests
    virtual_churn_tests.cpp)

target_link_libraries(virtual_churn_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_churn_tests)

add_test(NAME virtual_churn COMMAND virtual_churn_tests)

tessera_add_test_executable(virtual_focus_tests TEST virtual_focus
    SOURCES virtual_focus_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(virtual_scroll_index_tests TEST virtual_scroll_index
    SOURCES virtual_scroll_index_tests.cpp
    LIBS tessera_virtual)

add_executable(virtual_focus_churn_tests
    virtual_focus_churn_tests.cpp)

target_link_libraries(virtual_focus_churn_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_focus_churn_tests)

add_test(NAME virtual_focus_churn COMMAND virtual_focus_churn_tests)

tessera_add_test_executable(virtual_grid_rows_tests TEST virtual_grid_rows
    SOURCES virtual_grid_rows_tests.cpp
    LIBS tessera_virtual)

add_executable(virtual_collection_semantics_tests
    virtual_collection_semantics_tests.cpp)

target_link_libraries(virtual_collection_semantics_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_collection_semantics_tests)

add_test(NAME virtual_collection_semantics COMMAND virtual_collection_semantics_tests)

add_executable(virtual_announce_tests
    virtual_announce_tests.cpp)

target_link_libraries(virtual_announce_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_announce_tests)

add_test(NAME virtual_announce COMMAND virtual_announce_tests)

tessera_add_test_executable(realized_window_tests TEST realized_window
    SOURCES realized_window_tests.cpp
    LIBS tessera_virtual)

tessera_add_test_executable(windowed_range_tests TEST windowed_range
    SOURCES windowed_range_tests.cpp
    LIBS tessera_virtual)
