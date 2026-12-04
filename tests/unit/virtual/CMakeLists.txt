# SPDX-License-Identifier: MIT

# Tests for `tessera_virtual`; the slice registers its own executables and ctest names here so
# parallel slices never edit `tests/unit/CMakeLists.txt` at the same time.

add_executable(virtual_geometry_tests
    virtual_geometry_tests.cpp)

target_link_libraries(virtual_geometry_tests PRIVATE tessera_virtual)

add_test(NAME virtual_geometry COMMAND virtual_geometry_tests)

add_executable(virtual_geometry_scan_tests
    virtual_geometry_scan_tests.cpp)

target_link_libraries(virtual_geometry_scan_tests PRIVATE tessera_virtual)

add_test(NAME virtual_geometry_scan COMMAND virtual_geometry_scan_tests)

add_executable(virtual_allocation_tests
    virtual_allocation_tests.cpp)

target_link_libraries(virtual_allocation_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_allocation_tests)

add_test(NAME virtual_allocations COMMAND virtual_allocation_tests)

add_executable(virtual_anchor_tests
    virtual_anchor_tests.cpp)

target_link_libraries(virtual_anchor_tests PRIVATE tessera_virtual)

add_test(NAME virtual_anchor COMMAND virtual_anchor_tests)

add_executable(virtual_state_tests
    virtual_state_tests.cpp)

target_link_libraries(virtual_state_tests PRIVATE tessera_virtual)

add_test(NAME virtual_state COMMAND virtual_state_tests)

add_executable(virtual_data_source_tests
    virtual_data_source_tests.cpp)

target_link_libraries(virtual_data_source_tests PRIVATE tessera_virtual tessera_scene)

add_test(NAME virtual_data_source COMMAND virtual_data_source_tests)

add_executable(virtual_key_index_tests
    virtual_key_index_tests.cpp)

target_link_libraries(virtual_key_index_tests PRIVATE tessera_virtual)

add_test(NAME virtual_key_index COMMAND virtual_key_index_tests)

add_executable(virtual_pool_tests
    virtual_pool_tests.cpp)

target_link_libraries(virtual_pool_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_pool_tests)

add_test(NAME virtual_pool COMMAND virtual_pool_tests)

add_executable(virtual_range_tests
    virtual_range_tests.cpp)

target_link_libraries(virtual_range_tests PRIVATE tessera_virtual)

add_test(NAME virtual_range COMMAND virtual_range_tests)

add_executable(virtual_range_measure_tests
    virtual_range_measure_tests.cpp)

target_link_libraries(virtual_range_measure_tests PRIVATE tessera_virtual)

add_test(NAME virtual_range_measure COMMAND virtual_range_measure_tests)

add_executable(virtual_churn_tests
    virtual_churn_tests.cpp)

target_link_libraries(virtual_churn_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_churn_tests)

add_test(NAME virtual_churn COMMAND virtual_churn_tests)

add_executable(virtual_focus_tests
    virtual_focus_tests.cpp)

target_link_libraries(virtual_focus_tests PRIVATE tessera_virtual)

add_test(NAME virtual_focus COMMAND virtual_focus_tests)

add_executable(virtual_scroll_index_tests
    virtual_scroll_index_tests.cpp)

target_link_libraries(virtual_scroll_index_tests PRIVATE tessera_virtual)

add_test(NAME virtual_scroll_index COMMAND virtual_scroll_index_tests)

add_executable(virtual_focus_churn_tests
    virtual_focus_churn_tests.cpp)

target_link_libraries(virtual_focus_churn_tests PRIVATE tessera_virtual)

# Replaces the global operator new/delete to count allocations; see the helper's comment.
tessera_allow_allocator_override(virtual_focus_churn_tests)

add_test(NAME virtual_focus_churn COMMAND virtual_focus_churn_tests)

add_executable(virtual_grid_rows_tests
    virtual_grid_rows_tests.cpp)

target_link_libraries(virtual_grid_rows_tests PRIVATE tessera_virtual)

add_test(NAME virtual_grid_rows COMMAND virtual_grid_rows_tests)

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

add_executable(realized_window_tests
    realized_window_tests.cpp)

target_link_libraries(realized_window_tests PRIVATE tessera_virtual)

add_test(NAME realized_window COMMAND realized_window_tests)

add_executable(windowed_range_tests
    windowed_range_tests.cpp)

target_link_libraries(windowed_range_tests PRIVATE tessera_virtual)

add_test(NAME windowed_range COMMAND windowed_range_tests)
